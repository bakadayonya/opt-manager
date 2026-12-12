#include "manager.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <system_error>
#include <utility>

#include "fsutil.hpp"
#include "package.hpp"

namespace om {

Manager::Manager(fs::path config_path) : config_path_(std::move(config_path)) {}

void Manager::load() {
  auto result = config::load(config_path_);
  if (result) {
    config_ = std::move(*result);
  } else {
    std::cerr << "opt-manager: " << result.error() << "（使用默认配置）\n";
    config_ = Config{};
  }
}

void Manager::save() const {
  if (auto result = config::save(config_, config_path_); !result) {
    std::cerr << "opt-manager: " << result.error() << '\n';
  }
}

std::vector<Software> Manager::discover() const {
  std::vector<Software> result;
  std::error_code ec;
  const fs::path opt = fs::path(config_.opt_dir);
  const std::string bin_norm = fsutil::normalized(fs::path(config_.bin_dir));

  for (auto it = fs::directory_iterator(opt, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path dir = it->path();
    if (fsutil::is_hidden(dir)) continue;

    std::error_code d_ec;
    if (!fs::is_directory(dir, d_ec)) continue;

    // Skip the link directory itself (bin_dir is typically /opt/bin).
    if (fsutil::normalized(dir) == bin_norm) continue;

    Software sw;
    sw.name = dir.filename().string();
    sw.dir = dir;

    const fs::path bin = dir / "bin";
    std::error_code bin_ec;
    const bool has_bin = fs::is_directory(bin, bin_ec);
    if (has_bin) {
      sw.executables = fsutil::collect_executables(bin);
    } else {
      // No bin/ subdir: look directly for executables, or a single jar.
      sw.executables = fsutil::collect_executables(dir);
      if (sw.executables.empty()) sw.jar = fsutil::find_single_jar(dir);
    }

    // Load custom script wrappers declared by opt-manager.json.
    if (auto manifest = package::load(dir)) {
      sw.commands = std::move(manifest->commands);

      // Apply `exclude`: drop declared commands and auto-discovered
      // executables whose name is excluded (e.g. binaries that won't run).
      if (!manifest->exclude.empty()) {
        const auto excluded = [&](std::string_view name) {
          return std::ranges::find(manifest->exclude, name) != manifest->exclude.end();
        };
        std::erase_if(sw.commands, [&](const Command& c) { return excluded(c.name); });
        std::erase_if(sw.executables, [&](const fs::path& exe) {
          return excluded(exe.filename().string());
        });
        if (sw.executables.empty()) sw.jar.reset();
      }
    }

    // When a manifest declares commands and there is no bin/ subdir, those
    // commands are authoritative: drop same-named bare executables so the same
    // name is not offered both as a symlink and as a script.
    if (!has_bin && !sw.commands.empty()) {
      std::erase_if(sw.executables, [&](const fs::path& exe) {
        return std::ranges::any_of(sw.commands, [&](const Command& c) {
          return c.name == exe.filename().string();
        });
      });
      if (sw.executables.empty()) sw.jar.reset();
    }

    result.push_back(std::move(sw));
  }
  std::ranges::sort(result, {}, &Software::name);
  return result;
}

std::optional<Software> Manager::find_software(std::string_view name) const {
  auto software = discover();
  auto it = std::ranges::find_if(software, [&](const Software& sw) { return sw.name == name; });
  if (it == software.end()) return std::nullopt;
  return std::move(*it);
}

AddResult Manager::add(std::string_view software, std::span<const std::string> exe_names,
                       bool force, const ResolveFn& resolve, const RenameFn& rename) {
  AddResult result;
  const auto sw = find_software(software);
  if (!sw) {
    result.outcomes.push_back(
        {AddStatus::Missing, std::string(software), {},
         "软件不存在于 " + config_.opt_dir + " 下"});
    return result;
  }

  // Build candidate entries (symlinks from executables + scripts from commands).
  struct Candidate {
    std::string name;
    Entry entry;
  };
  std::vector<Candidate> candidates;
  candidates.reserve(sw->executables.size() + sw->commands.size() + 1);

  for (const auto& exe : sw->executables) {
    Entry e{exe.filename().string(), exe.string(), sw->name, LinkKind::Symlink, {}};
    candidates.push_back({e.link, std::move(e)});
  }
  for (const auto& cmd : sw->commands) {
    Entry e{cmd.name, cmd.program, sw->name, LinkKind::Script, cmd.argv};
    candidates.push_back({e.link, std::move(e)});
  }
  // A software with a single jar (and no other candidates) gets a java wrapper.
  if (candidates.empty() && sw->jar) {
    const std::string jar = sw->jar->string();
    Entry e{sw->name, jar, sw->name, LinkKind::Script, {"java", "-jar", jar}};
    candidates.push_back({e.link, std::move(e)});
  }

  // Select: all, or the named subset.
  std::vector<Candidate> selected;
  if (exe_names.empty()) {
    selected = candidates;
  } else {
    for (const auto& name : exe_names) {
      auto it = std::ranges::find_if(candidates, [&](const Candidate& c) {
        return c.name == name;
      });
      if (it == candidates.end()) {
        result.outcomes.push_back(
            {AddStatus::Missing, name, {},
             "可执行文件或命令 '" + name + "' 不存在于 " + sw->dir.string()});
      } else {
        selected.push_back(std::move(*it));
      }
    }
  }

  for (auto& c : selected) {
    result.outcomes.push_back(add_one(c.entry, force, resolve, rename));
  }

  // Persist: duplicate detection may have recorded an unmanaged link, and
  // opt_dir/bin_dir overrides should be reflected too.
  save();
  return result;
}

AddOutcome Manager::add_one(const Entry& e, bool force, const ResolveFn& resolve,
                            const RenameFn& rename) {
  AddOutcome o;
  o.link = e.link;
  o.target = e.target;

  Entry entry = e;  // mutable copy (Rename mutates the link name)

  while (true) {
    // 1. Source must exist. Bare command names (no '/') resolve via PATH and
    //    are trusted without a filesystem check.
    std::error_code ec;
    if (entry.target.find('/') != std::string::npos && !fs::exists(entry.target, ec)) {
      o.status = AddStatus::Missing;
      o.link = entry.link;
      o.detail = "目标不存在: " + entry.target;
      return o;
    }

    const fs::path link_path = om::link_path(config_, entry.link);

    // 2. Link already matches -> duplicate.
    if (fsutil::link_matches(link_path, entry)) {
      o.status = AddStatus::Duplicate;
      o.link = entry.link;
      o.detail = entry.kind == LinkKind::Script ? "已存在指向同一目标的脚本"
                                                : "已存在指向同一目标的链接";
      if (!find_entry(config_, entry.link)) config_.entries.push_back(entry);
      return o;
    }

    // 3. Link name recorded for another target -> conflict.
    bool conflict = false;
    if (const Entry* existing = find_entry(config_, entry.link)) {
      conflict = existing->target != entry.target || existing->kind != entry.kind;
      if (!conflict) {
        std::erase_if(config_.entries,
                      [&](const Entry& x) { return x.link == entry.link; });
      }
    }
    // 4. Something else occupies the link path -> conflict.
    if (!conflict && (fs::exists(link_path, ec) || fs::is_symlink(link_path, ec))) {
      conflict = true;
    }

    if (conflict && !force) {
      o.status = AddStatus::Conflict;
      o.link = entry.link;
      o.detail = [&]() -> std::string {
        if (const Entry* existing = find_entry(config_, entry.link)) {
          return "链接名 '" + entry.link + "' 已被软件 '" + existing->software +
                 "' 占用（指向 " + existing->target + "）";
        }
        return "链接名 '" + entry.link + "' 已被现有文件占用";
      }();

      if (!resolve) return o;
      const ConflictAction action = resolve(o.detail);
      if (action == ConflictAction::Skip) return o;
      if (action == ConflictAction::Overwrite) {
        force = true;
        continue;
      }
      // Rename: get a new name and retry.
      if (rename) {
        if (auto name = rename(); name && !name->empty()) {
          entry.link = *name;
          continue;
        }
      }
      return o;
    }

    break;  // proceed to create (force, or no conflict)
  }

  // Remove any existing entry / file, then create.
  std::error_code ec;
  std::erase_if(config_.entries,
                [&](const Entry& x) { return x.link == entry.link; });
  const fs::path link_path = om::link_path(config_, entry.link);
  if (fs::exists(link_path, ec) || fs::is_symlink(link_path, ec)) {
    fs::remove(link_path, ec);
  }

  std::error_code cec;
  fs::create_directories(link_path.parent_path(), cec);
  if (entry.kind == LinkKind::Script) {
    std::ofstream out(link_path);
    if (!out) {
      o.status = AddStatus::Conflict;
      o.link = entry.link;
      o.detail = "无法创建脚本 " + link_path.string();
      return o;
    }
    out << fsutil::render_script(entry.argv);
    out.close();
    fs::permissions(link_path,
                    fs::perms::owner_all | fs::perms::group_read |
                        fs::perms::group_exec | fs::perms::others_read |
                        fs::perms::others_exec,
                    cec);
  } else {
    fs::create_symlink(entry.target, link_path, cec);
    if (cec) {
      o.status = AddStatus::Conflict;
      o.link = entry.link;
      o.detail = "无法创建链接: " + cec.message();
      return o;
    }
  }

  config_.entries.push_back(entry);
  o.status = AddStatus::Added;
  o.link = entry.link;
  return o;
}

int Manager::remove(std::string_view software, std::span<const std::string> links) {
  int removed = 0;
  const auto should_remove = [&](const Entry& e) {
    if (e.software != software) return false;
    return links.empty() || std::ranges::find(links, e.link) != links.end();
  };

  std::vector<Entry> remaining;
  remaining.reserve(config_.entries.size());
  for (const auto& e : config_.entries) {
    if (should_remove(e)) {
      std::error_code ec;
      fs::remove(om::link_path(config_, e.link), ec);
      ++removed;
    } else {
      remaining.push_back(e);
    }
  }
  if (removed) {
    config_.entries = std::move(remaining);
    save();
  }
  return removed;
}

int Manager::adopt() {
  int adopted = 0;
  std::error_code ec;
  const std::string opt_norm = fsutil::normalized(fs::path(config_.opt_dir));

  for (auto it = fs::directory_iterator(fs::path(config_.bin_dir), ec);
       !ec && it != fs::directory_iterator(); ++it) {
    const fs::path p = it->path();
    std::error_code sec;
    if (!fs::is_symlink(p, sec)) continue;  // only adopt symlinks

    const std::string link = p.filename().string();
    if (find_entry(config_, link)) continue;  // already managed

    const std::string target = fsutil::resolve_symlink(p);
    if (target.empty()) continue;

    // Infer software name from target path under opt_dir.
    std::string software = link;
    if (target.rfind(opt_norm, 0) == 0) {
      std::string rel = target.substr(opt_norm.size());
      rel.erase(0, rel.find_first_not_of('/'));
      const auto slash = rel.find('/');
      if (slash != std::string::npos) software = rel.substr(0, slash);
    }

    config_.entries.push_back({link, target, software, LinkKind::Symlink, {}});
    ++adopted;
  }
  if (adopted) save();
  return adopted;
}

RebuildSummary Manager::rebuild() {
  RebuildSummary summary;
  std::error_code ec;
  const fs::path bin = fs::path(config_.bin_dir);
  fs::create_directories(bin, ec);

  // Snapshot entries, then reset (add_one re-populates from the snapshot).
  const std::vector<Entry> snapshot = std::move(config_.entries);
  config_.entries.clear();

  for (const auto& e : snapshot) {
    const fs::path link_path = om::link_path(config_, e.link);

    // Already correct (same path / same content): skip, don't recreate.
    if (fsutil::link_matches(link_path, e)) {
      config_.entries.push_back(e);
      ++summary.skipped;
      continue;
    }

    // Regular file already occupies the name: user-managed file wins.
    if (fs::is_regular_file(link_path, ec)) {
      config_.entries.push_back(e);  // keep entry for status reporting
      ++summary.kept;
      std::cerr << "保留: " << e.link << "（已有普通文件，跳过）\n";
      continue;
    }

    if (e.target.find('/') != std::string::npos && !fs::exists(e.target, ec)) {
      ++summary.missing;
      std::cerr << "不存在: " << e.link << " -> " << e.target << '\n';
      config_.entries.push_back(e);  // keep so status reports 目标缺失
      continue;
    }

    // Remove any stale link (symlink pointing elsewhere) and recreate.
    if (fs::exists(link_path, ec) || fs::is_symlink(link_path, ec)) {
      fs::remove(link_path, ec);
    }
    const AddOutcome o = add_one(e, /*force=*/true, /*resolve=*/{}, /*rename=*/{});
    if (o.status == AddStatus::Added) ++summary.created;
    else std::cerr << "失败: " << e.link << " (" << o.detail << ")\n";
  }

  // Remove orphan symlinks not in config (best-effort cleanup).
  for (auto it = fs::directory_iterator(bin, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path p = it->path();
    std::error_code sec;
    if (!fs::is_symlink(p, sec)) continue;
    if (!find_entry(config_, p.filename().string())) fs::remove(p, sec);
  }

  save();
  return summary;
}

SyncSummary Manager::sync() {
  SyncSummary summary;
  std::error_code ec;
  const fs::path bin = fs::path(config_.bin_dir);
  fs::create_directories(bin, ec);

  const std::vector<Entry> snapshot = std::move(config_.entries);
  config_.entries.clear();

  // Repair managed entries (re-populates config).
  for (const auto& e : snapshot) {
    const fs::path link_path = om::link_path(config_, e.link);

    if (fsutil::link_matches(link_path, e)) {
      config_.entries.push_back(e);  // healthy
      ++summary.skipped;
      continue;
    }
    if (fs::is_regular_file(link_path, ec)) {
      config_.entries.push_back(e);  // keep; user-managed file wins
      ++summary.kept;
      std::cerr << "保留: " << e.link << "（已有普通文件，跳过）\n";
      continue;
    }
    if (e.target.find('/') != std::string::npos && !fs::exists(e.target, ec)) {
      ++summary.missing;
      std::cerr << "不存在: " << e.link << " -> " << e.target << '\n';
      config_.entries.push_back(e);  // keep so status reports 目标缺失
      continue;
    }
    if (fs::exists(link_path, ec) || fs::is_symlink(link_path, ec)) {
      fs::remove(link_path, ec);
      ++summary.repaired;
    }
    if (add_one(e, /*force=*/true, /*resolve=*/{}, /*rename=*/{}).status ==
        AddStatus::Added)
      ++summary.created;
  }

  // Detect orphan links (symlinks in bin_dir not in config).
  for (auto it = fs::directory_iterator(bin, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path p = it->path();
    std::error_code sec;
    if (!fs::is_symlink(p, sec)) continue;
    if (!find_entry(config_, p.filename().string())) ++summary.orphan;
  }

  save();
  return summary;
}

}  // namespace om

#include "manager.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <system_error>
#include <utility>

#include "fsutil.hpp"

namespace om {

namespace {

// Ask the user (via the injected callback) to overwrite a conflict.
bool ask_overwrite(const ConfirmFn& confirm, const std::string& detail) {
  return confirm && confirm(detail);
}

}  // namespace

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
    if (fs::is_directory(bin, bin_ec)) {
      sw.executables = fsutil::collect_executables(bin);
    } else {
      // No bin/ subdir: look directly for executables, or a single jar.
      sw.executables = fsutil::collect_executables(dir);
      if (sw.executables.empty()) sw.jar = fsutil::find_single_jar(dir);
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
                       bool force, const ConfirmFn& confirm) {
  AddResult result;
  const auto sw = find_software(software);
  if (!sw) {
    result.outcomes.push_back(
        {AddStatus::Missing, std::string(software), {},
         "软件不存在于 " + config_.opt_dir + " 下"});
    return result;
  }

  // Select executables: all, or the named subset.
  std::vector<fs::path> targets;
  if (exe_names.empty()) {
    targets = sw->executables;
  } else {
    for (const auto& name : exe_names) {
      auto it = std::ranges::find_if(sw->executables, [&](const fs::path& exe) {
        return exe.filename().string() == name;
      });
      if (it == sw->executables.end()) {
        result.outcomes.push_back(
            {AddStatus::Missing, name, {},
             "可执行文件 '" + name + "' 不存在于 " + sw->dir.string()});
      } else {
        targets.push_back(*it);
      }
    }
  }

  for (const auto& exe : targets) {
    const Entry e{exe.filename().string(), exe.string(), sw->name, LinkKind::Symlink};
    result.outcomes.push_back(add_one(e, force, confirm));
  }

  // A software with a single jar (and no plain executables) gets a wrapper.
  if (targets.empty() && sw->jar && exe_names.empty()) {
    const Entry e{sw->name, sw->jar->string(), sw->name, LinkKind::Wrapper};
    result.outcomes.push_back(add_one(e, force, confirm));
  }

  // Persist: duplicate detection may have recorded an unmanaged link, and
  // opt_dir/bin_dir overrides should be reflected too.
  save();
  return result;
}

AddOutcome Manager::add_one(const Entry& e, bool force, const ConfirmFn& confirm) {
  AddOutcome o;
  o.link = e.link;
  o.target = e.target;

  // 1. Source must exist.
  std::error_code ec;
  if (!fs::exists(e.target, ec)) {
    o.status = AddStatus::Missing;
    o.detail = "目标不存在: " + e.target;
    return o;
  }

  const fs::path link_path = om::link_path(config_, e.link);

  // 2. Link already matches -> duplicate.
  if (fsutil::link_matches(link_path, e)) {
    o.status = AddStatus::Duplicate;
    o.detail = e.kind == LinkKind::Wrapper ? "已存在指向同一目标的包装脚本"
                                           : "已存在指向同一目标的链接";
    if (!find_entry(config_, e.link)) config_.entries.push_back(e);
    return o;
  }

  // 3. Link name recorded for another target -> conflict.
  if (const Entry* existing = find_entry(config_, e.link)) {
    if (existing->target != e.target || existing->kind != e.kind) {
      if (!force) {
        o.status = AddStatus::Conflict;
        o.detail = "链接名 '" + e.link + "' 已被软件 '" + existing->software +
                   "' 占用（指向 " + existing->target + "）";
        if (!ask_overwrite(confirm, o.detail)) return o;
        force = true;  // user confirmed: also overwrite any on-disk file below
      }
    }
    std::erase_if(config_.entries, [&](const Entry& x) { return x.link == e.link; });
  }

  // 4. Something else occupies the link path -> conflict.
  if (fs::exists(link_path, ec) || fs::is_symlink(link_path, ec)) {
    if (!force) {
      o.status = AddStatus::Conflict;
      o.detail = "链接名 '" + e.link + "' 已被现有文件占用";
      if (!ask_overwrite(confirm, o.detail)) return o;
    }
    fs::remove(link_path, ec);
  }

  // 5. Create the link (symlink or wrapper script).
  std::error_code cec;
  fs::create_directories(link_path.parent_path(), cec);
  if (e.kind == LinkKind::Wrapper) {
    std::ofstream out(link_path);
    if (!out) {
      o.status = AddStatus::Conflict;
      o.detail = "无法创建包装脚本 " + link_path.string();
      return o;
    }
    out << "#!/bin/sh\n\nexec java -jar \"" << e.target << "\" \"$@\"\n";
    out.close();
    fs::permissions(link_path,
                    fs::perms::owner_all | fs::perms::group_read |
                        fs::perms::group_exec | fs::perms::others_read |
                        fs::perms::others_exec,
                    cec);
  } else {
    fs::create_symlink(e.target, link_path, cec);
    if (cec) {
      o.status = AddStatus::Conflict;
      o.detail = "无法创建链接: " + cec.message();
      return o;
    }
  }

  config_.entries.push_back(e);
  o.status = AddStatus::Added;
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

    config_.entries.push_back({link, target, software, LinkKind::Symlink});
    ++adopted;
  }
  if (adopted) save();
  return adopted;
}

RebuildSummary Manager::rebuild() {
  RebuildSummary summary;
  std::error_code ec;
  const fs::path bin = fs::path(config_.bin_dir);

  // Snapshot entries, then reset (add_one re-populates from the snapshot).
  const std::vector<Entry> snapshot = std::move(config_.entries);
  config_.entries.clear();

  if (fs::exists(bin, ec)) fs::remove_all(bin, ec);
  fs::create_directories(bin, ec);

  for (const auto& e : snapshot) {
    const AddOutcome o = add_one(e, /*force=*/true, /*confirm=*/{});
    if (o.status == AddStatus::Added) {
      ++summary.created;
    } else if (o.status == AddStatus::Missing) {
      ++summary.missing;
      std::cerr << "不存在: " << e.link << " -> " << e.target << '\n';
    } else {
      std::cerr << "失败: " << e.link << " (" << o.detail << ")\n";
    }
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
    if (!fs::exists(e.target, ec)) {
      ++summary.missing;
      std::cerr << "不存在: " << e.link << " -> " << e.target << '\n';
      config_.entries.push_back(e);  // keep so status reports 目标缺失
      continue;
    }
    if (fsutil::link_matches(link_path, e)) {
      config_.entries.push_back(e);  // healthy
      continue;
    }
    if (fs::exists(link_path, ec)) {
      fs::remove(link_path, ec);
      ++summary.repaired;
    }
    if (add_one(e, /*force=*/true, /*confirm=*/{}).status == AddStatus::Added)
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

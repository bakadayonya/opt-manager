#include "manager.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <system_error>

namespace om {

namespace {

// Absolute, lexically-normalized path for comparisons.
std::string norm(const fs::path& p) {
  std::error_code ec;
  fs::path a = fs::absolute(p, ec);
  if (ec) a = p;
  return a.lexically_normal().string();
}

bool has_exec_bit(const fs::path& p) {
  std::error_code ec;
  auto st = fs::status(p, ec);
  if (ec) return false;
  auto perms = st.permissions();
  using fs::perms;
  return (perms & (perms::owner_exec | perms::group_exec | perms::others_exec)) !=
         perms::none;
}

bool is_hidden(const fs::path& p) {
  const std::string n = p.filename().string();
  return !n.empty() && n[0] == '.';
}

bool has_suffix_ci(const std::string& s, std::string_view suffix) {
  if (s.size() < suffix.size()) return false;
  std::string tail = s.substr(s.size() - suffix.size());
  std::transform(tail.begin(), tail.end(), tail.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return tail == suffix;
}

// Collect executable candidates (regular files with exec bit, or symlinks)
// from a directory, excluding scripts for other OSes and hidden files.
std::vector<fs::path> collect_executables(const fs::path& dir) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path p = it->path();
    if (is_hidden(p)) continue;
    if (has_suffix_ci(p.filename().string(), ".bat") ||
        has_suffix_ci(p.filename().string(), ".cmd") ||
        has_suffix_ci(p.filename().string(), ".exe"))
      continue;

    std::error_code st_ec;
    if (fs::is_symlink(p, st_ec)) {
      out.push_back(p);
      continue;
    }
    if (fs::is_regular_file(p, st_ec) && has_exec_bit(p)) {
      out.push_back(p);
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

std::optional<fs::path> find_single_jar(const fs::path& dir) {
  std::optional<fs::path> jar;
  std::error_code ec;
  for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path p = it->path();
    if (has_suffix_ci(p.filename().string(), ".jar")) {
      if (jar) return std::nullopt;  // more than one jar -> ambiguous
      jar = p;
    }
  }
  return jar;
}

}  // namespace

fs::path Manager::default_config_path() {
  const char* xdg = std::getenv("XDG_CONFIG_HOME");
  fs::path base;
  if (xdg && *xdg) {
    base = xdg;
  } else if (const char* home = std::getenv("HOME")) {
    base = fs::path(home) / ".config";
  } else {
    base = fs::current_path() / ".config";
  }
  return base / "opt-manager" / "config.json";
}

Manager::Manager(fs::path config_path) : config_path_(std::move(config_path)) {}

void Manager::load() { load_from(config_path_); }

void Manager::load_from(const fs::path& path) {
  config_ = Config{};  // reset to defaults
  std::error_code ec;
  if (!fs::exists(path, ec)) return;

  std::ifstream in(path);
  if (!in) return;
  std::ostringstream ss;
  ss << in.rdbuf();

  try {
    auto root = om::json::parse(ss.str());
    if (!root.is_object()) return;
    if (auto v = root.get_int("version")) config_.version = static_cast<int>(*v);
    if (auto v = root.get_string("opt_dir")) config_.opt_dir = *v;
    if (auto v = root.get_string("bin_dir")) config_.bin_dir = *v;
    if (const auto* arr = root.find("entries"); arr && arr->is_array()) {
      for (const auto& item : arr->as_array()) {
        if (!item.is_object()) continue;
        Entry e;
        if (auto v = item.get_string("link")) e.link = *v;
        if (auto v = item.get_string("target")) e.target = *v;
        if (auto v = item.get_string("software")) e.software = *v;
        if (auto v = item.get_string("kind")) e.kind = *v;
        if (!e.link.empty() && !e.target.empty()) config_.entries.push_back(std::move(e));
      }
    }
  } catch (const std::exception&) {
    // Malformed config: keep defaults rather than crash.
  }
}

void Manager::save() const {
  using om::json::Value;
  Value root(om::json::Object{});
  root.set("version", Value(config_.version));
  root.set("opt_dir", Value(config_.opt_dir));
  root.set("bin_dir", Value(config_.bin_dir));

  Value arr(om::json::Array{});
  for (const auto& e : config_.entries) {
    Value o(om::json::Object{});
    o.set("link", Value(e.link));
    o.set("target", Value(e.target));
    o.set("software", Value(e.software));
    o.set("kind", Value(e.kind));
    arr.push(std::move(o));
  }
  root.set("entries", std::move(arr));

  std::error_code ec;
  fs::create_directories(config_path_.parent_path(), ec);

  std::ofstream out(config_path_);
  if (!out) {
    std::cerr << "opt-manager: 无法写入配置 " << config_path_ << '\n';
    return;
  }
  out << om::json::dump(root) << '\n';
}

std::vector<Software> Manager::discover() const {
  std::vector<Software> result;
  std::error_code ec;
  fs::path opt = fs::path(config_.opt_dir);

  for (auto it = fs::directory_iterator(opt, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path dir = it->path();
    if (is_hidden(dir)) continue;

    std::error_code d_ec;
    if (!fs::is_directory(dir, d_ec)) continue;

    // Skip the link directory itself (bin_dir is typically /opt/bin).
    if (norm(dir) == norm(fs::path(config_.bin_dir))) continue;

    Software sw;
    sw.name = dir.filename().string();
    sw.dir = dir;

    fs::path bin = dir / "bin";
    std::error_code bin_ec;
    if (fs::is_directory(bin, bin_ec)) {
      sw.executables = collect_executables(bin);
    } else {
      // No bin/ subdir: look directly for executables, or a single jar.
      sw.executables = collect_executables(dir);
      if (sw.executables.empty()) sw.jar = find_single_jar(dir);
    }
    result.push_back(std::move(sw));
  }
  std::sort(result.begin(), result.end(),
            [](const Software& a, const Software& b) { return a.name < b.name; });
  return result;
}

std::optional<Software> Manager::find_software(const std::string& name) const {
  for (auto& sw : discover()) {
    if (sw.name == name) return sw;
  }
  return std::nullopt;
}

const Entry* Manager::find_entry(const std::string& link) const {
  for (const auto& e : config_.entries)
    if (e.link == link) return &e;
  return nullptr;
}

Entry* Manager::find_entry(const std::string& link) {
  for (auto& e : config_.entries)
    if (e.link == link) return &e;
  return nullptr;
}

bool Manager::remove_entry(const std::string& link) {
  auto it = std::remove_if(config_.entries.begin(), config_.entries.end(),
                           [&](const Entry& e) { return e.link == link; });
  if (it == config_.entries.end()) return false;
  config_.entries.erase(it, config_.entries.end());
  return true;
}

namespace {

// Resolve what a symlink points to, as a normalized absolute string.
std::string resolve_symlink(const fs::path& link) {
  std::error_code ec;
  fs::path t = fs::read_symlink(link, ec);
  if (ec) return {};
  if (t.is_relative()) t = link.parent_path() / t;
  return norm(t);
}

// Does the on-disk link (symlink or wrapper script) already match this entry?
bool link_matches(const fs::path& link_path, const Entry& e) {
  std::error_code ec;
  if (e.kind == "wrapper") {
    if (!fs::is_regular_file(link_path, ec)) return false;
    std::ifstream in(link_path);
    if (!in) return false;
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    return content.find(e.target) != std::string::npos;
  }
  if (!fs::is_symlink(link_path, ec)) return false;
  return resolve_symlink(link_path) == norm(e.target);
}

}  // namespace

AddResult Manager::add(const std::string& software, const std::vector<std::string>& exe_names,
                       bool force, bool interactive) {
  AddResult result;
  auto sw = find_software(software);
  if (!sw) {
    AddOutcome o;
    o.status = AddStatus::Missing;
    o.link = software;
    o.detail = "软件不存在于 " + config_.opt_dir + " 下";
    result.outcomes.push_back(std::move(o));
    return result;
  }

  // Build the set of executables to add.
  std::vector<fs::path> targets;
  if (exe_names.empty()) {
    targets = sw->executables;
  } else {
    for (const auto& name : exe_names) {
      bool found = false;
      for (const auto& exe : sw->executables) {
        if (exe.filename().string() == name) {
          targets.push_back(exe);
          found = true;
          break;
        }
      }
      if (!found) {
        AddOutcome o;
        o.status = AddStatus::Missing;
        o.link = name;
        o.detail = "可执行文件 '" + name + "' 不存在于 " + sw->dir.string();
        result.outcomes.push_back(std::move(o));
      }
    }
  }

  for (const auto& exe : targets) {
    Entry e;
    e.link = exe.filename().string();
    e.target = exe.string();
    e.software = sw->name;
    e.kind = "symlink";
    result.outcomes.push_back(add_one(e, force, interactive));
    if (result.outcomes.back().status == AddStatus::Added) result.changed = true;
  }

  // If there are no plain executables but a single jar, offer a wrapper.
  if (targets.empty() && sw->jar && exe_names.empty()) {
    result.outcomes.push_back(add_wrapper(*sw, force, interactive));
    if (result.outcomes.back().status == AddStatus::Added) result.changed = true;
  }

  // Always persist: duplicate detection may have recorded an unmanaged link,
  // and opt_dir/bin_dir overrides should be reflected too.
  save();
  return result;
}

AddOutcome Manager::add_wrapper(const Software& sw, bool force, bool interactive) {
  Entry e{sw.name, sw.jar->string(), sw.name, "wrapper"};
  return add_one(e, force, interactive);
}

AddOutcome Manager::add_one(const Entry& e, bool force, bool interactive) {
  AddOutcome o;
  o.link = e.link;
  o.target = e.target;

  // 1. Does the source actually exist?
  std::error_code ec;
  if (!fs::exists(e.target, ec)) {
    o.status = AddStatus::Missing;
    o.detail = "目标不存在: " + e.target;
    return o;
  }

  const fs::path link_path = link_path_for(e.link);

  // 2. Link on disk already matches our entry -> duplicate.
  if (link_matches(link_path, e)) {
    o.status = AddStatus::Duplicate;
    o.detail = e.kind == "wrapper" ? "已存在指向同一目标的包装脚本"
                                   : "已存在指向同一目标的链接";
    if (!find_entry(e.link)) config_.entries.push_back(e);
    return o;
  }

  // 3. Conflict: link name recorded for another target.
  if (const Entry* existing = find_entry(e.link)) {
    if (existing->target != e.target || existing->kind != e.kind) {
      if (!force) {
        o.status = AddStatus::Conflict;
        o.detail = "链接名 '" + e.link + "' 已被软件 '" + existing->software +
                   "' 占用（指向 " + existing->target + "）";
        if (interactive) {
          std::cerr << "冲突: " << o.detail << "\n是否覆盖? [y/N] ";
          std::string line;
          if (std::getline(std::cin, line) && (line == "y" || line == "Y")) force = true;
        }
        if (!force) return o;
      }
    }
    remove_entry(e.link);
  }

  // 4. Something else already occupies the link path.
  if (fs::exists(link_path, ec) || fs::is_symlink(link_path, ec)) {
    if (!force) {
      o.status = AddStatus::Conflict;
      o.detail = "链接名 '" + e.link + "' 已被现有文件占用";
      if (interactive) {
        std::cerr << "冲突: " << o.detail << "\n是否覆盖? [y/N] ";
        std::string line;
        if (std::getline(std::cin, line) && (line == "y" || line == "Y")) force = true;
      }
      if (!force) return o;
    }
    fs::remove(link_path, ec);
  }

  // 5. Create the link (symlink or wrapper script).
  std::error_code cec;
  fs::create_directories(link_path.parent_path(), cec);
  if (e.kind == "wrapper") {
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

int Manager::remove(const std::string& software, const std::vector<std::string>& links) {
  int removed = 0;
  std::vector<Entry> remaining;
  for (auto& e : config_.entries) {
    bool match_software = (e.software == software);
    bool match_link = links.empty() ||
                      std::find(links.begin(), links.end(), e.link) != links.end();
    if (match_software && match_link) {
      std::error_code ec;
      fs::remove(link_path_for(e.link), ec);
      ++removed;
    } else {
      remaining.push_back(std::move(e));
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
  fs::path bin = fs::path(config_.bin_dir);
  for (auto it = fs::directory_iterator(bin, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path p = it->path();
    std::error_code sec;
    if (!fs::is_symlink(p, sec)) continue;  // only adopt symlinks

    const std::string link = p.filename().string();
    if (find_entry(link)) continue;  // already managed

    std::string target = resolve_symlink(p);
    if (target.empty()) continue;

    // Infer software name from target path under opt_dir.
    const std::string opt = norm(config_.opt_dir);
    std::string software = link;
    if (target.rfind(opt, 0) == 0) {
      std::string rel = target.substr(opt.size());
      rel.erase(0, rel.find_first_not_of('/'));
      auto slash = rel.find('/');
      if (slash != std::string::npos) software = rel.substr(0, slash);
    }

    config_.entries.push_back(Entry{link, target, software, "symlink"});
    ++adopted;
  }
  if (adopted) save();
  return adopted;
}

void Manager::rebuild() {
  std::error_code ec;
  const fs::path bin = fs::path(config_.bin_dir);

  // Snapshot entries, then reset config entries (add_one re-populates them).
  const std::vector<Entry> snapshot = config_.entries;
  config_.entries.clear();

  // Clear the bin dir (best-effort; leave it if removal fails).
  if (fs::exists(bin, ec)) {
    fs::remove_all(bin, ec);
  }
  fs::create_directories(bin, ec);

  std::cout << "已清空 " << bin << '\n';

  int created = 0, missing = 0;
  for (const auto& e : snapshot) {
    AddOutcome o = add_one(e, /*force=*/true, /*interactive=*/false);
    if (o.status == AddStatus::Added) {
      ++created;
    } else if (o.status == AddStatus::Missing) {
      ++missing;
      std::cerr << "不存在: " << e.link << " -> " << e.target << '\n';
    } else {
      std::cerr << "失败: " << e.link << " (" << o.detail << ")\n";
    }
  }
  save();
  std::cout << "重建完成: 创建 " << created << " 个链接";
  if (missing) std::cout << "，" << missing << " 个目标缺失";
  std::cout << '\n';
}

void Manager::sync() {
  std::error_code ec;
  const fs::path bin = fs::path(config_.bin_dir);
  fs::create_directories(bin, ec);

  const std::vector<Entry> snapshot = config_.entries;
  config_.entries.clear();

  int created = 0, repaired = 0, orphan = 0, missing = 0;

  // Repair managed entries (re-populates config via add_one).
  for (const auto& e : snapshot) {
    const fs::path link_path = link_path_for(e.link);
    if (!fs::exists(e.target, ec)) {
      ++missing;
      std::cerr << "不存在: " << e.link << " -> " << e.target << '\n';
      config_.entries.push_back(e);  // keep entry so status reports 目标缺失
      continue;
    }
    if (link_matches(link_path, e)) {
      config_.entries.push_back(e);  // keep as-is
      continue;
    }
    if (fs::exists(link_path, ec)) {
      fs::remove(link_path, ec);
      ++repaired;
    }
    AddOutcome o = add_one(e, /*force=*/true, /*interactive=*/false);
    if (o.status == AddStatus::Added) ++created;
  }

  // Detect orphan links (symlinks in bin_dir not in config).
  for (auto it = fs::directory_iterator(bin, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path p = it->path();
    std::error_code sec;
    if (!fs::is_symlink(p, sec)) continue;
    if (!find_entry(p.filename().string())) ++orphan;
  }

  save();
  std::cout << "同步完成: 新建 " << created << "，修复 " << repaired;
  if (orphan) std::cout << "，孤儿链接 " << orphan;
  if (missing) std::cout << "，目标缺失 " << missing;
  std::cout << '\n';
}

}  // namespace om

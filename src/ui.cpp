#include "ui.hpp"

#include <map>
#include <print>
#include <string>
#include <vector>

#include "fsutil.hpp"

namespace om::ui {

std::string usage() {
  return
      "opt-manager — 管理 /opt 下软件到 /opt/bin 的链接\n"
      "\n"
      "用法:\n"
      "  opt-manager                进入交互模式\n"
      "  opt-manager list           列出 /opt 下的软件及其可执行文件\n"
      "  opt-manager status         显示已管理的链接及健康状态\n"
      "  opt-manager add <软件> [exe...]  添加软件的可执行文件/命令\n"
      "  opt-manager remove <软件> [链接...] 移除链接\n"
      "  opt-manager adopt          把 /opt/bin 里已有的软链接纳入管理\n"
      "  opt-manager sync           修复缺失链接、报告孤儿/失效\n"
      "  opt-manager rebuild        清空 /opt/bin 并从配置重建\n"
      "\n"
      "选项:\n"
      "  --config <文件>  配置文件路径（默认 ~/.config/opt-manager/config.json）\n"
      "  --opt <目录>     软件根目录（默认 /opt）\n"
      "  --bin <目录>     链接目录（默认 /opt/bin）\n"
      "  -y, --yes        非交互；冲突时覆盖\n"
      "  -h, --help       显示帮助\n";
}

std::string link_status(const Entry& e, const Config& cfg) {
  std::error_code ec;
  const fs::path p = om::link_path(cfg, e.link);

  if (e.kind == LinkKind::Script) {
    if (!fs::exists(p, ec)) return "链接缺失";
    return fsutil::link_matches(p, e) ? "正常" : "内容不一致";
  }

  // Symlink.
  if (e.target.find('/') != std::string::npos && !fs::exists(e.target, ec))
    return "目标缺失";
  if (fsutil::link_matches(p, e)) return "正常";
  if (fs::is_symlink(p, ec)) return "指向不一致";
  if (fs::exists(p, ec)) return "被普通文件占用";
  return "链接缺失";
}

namespace {

// Collect every link-name a software package provides (executables, commands,
// and the jar wrapper name), mapped to the providing software name.
std::map<std::string, std::vector<std::string>> name_providers(
    std::span<const Software> software) {
  std::map<std::string, std::vector<std::string>> providers;
  for (const auto& sw : software) {
    std::vector<std::string> names;
    for (const auto& exe : sw.executables) names.push_back(exe.filename().string());
    for (const auto& cmd : sw.commands) names.push_back(cmd.name);
    if (sw.jar) names.push_back(sw.name);

    for (auto& n : names) {
      auto& v = providers[n];
      if (std::ranges::find(v, sw.name) == v.end()) v.push_back(sw.name);
    }
  }
  return providers;
}

// Mark a name as conflicting (provided by >1 package).
std::string conflict_mark(const std::string& name,
                          const std::map<std::string, std::vector<std::string>>& providers) {
  const auto it = providers.find(name);
  if (it == providers.end() || it->second.size() <= 1) return {};
  std::string s = "  [冲突: ";
  for (size_t i = 0; i < it->second.size(); ++i) {
    if (i) s += ", ";
    s += it->second[i];
  }
  return s + "]";
}

}  // namespace

void print_list(const Config& cfg, std::span<const Software> software) {
  const auto providers = name_providers(software);

  std::print("=== /opt 软件一览（{}） ===\n", cfg.opt_dir);
  for (const auto& sw : software) {
    std::print("\n[{}]  {}\n", sw.name, sw.dir.string());
    for (const auto& exe : sw.executables) {
      const std::string name = exe.filename().string();
      const Entry* e = find_entry(cfg, name);
      std::print("  · {}", name);
      if (e) std::print("  -> {}/{} [已管理]", cfg.bin_dir, e->link);
      std::print("{}\n", conflict_mark(name, providers));
    }
    for (const auto& cmd : sw.commands) {
      const Entry* e = find_entry(cfg, cmd.name);
      std::print("  · {} (脚本)", cmd.name);
      if (e) std::print("  -> {}/{} [已管理]", cfg.bin_dir, e->link);
      std::print("{}\n", conflict_mark(cmd.name, providers));
    }
    if (sw.executables.empty() && sw.commands.empty() && sw.jar) {
      std::print("  · 单个 jar: {}（可用 add 生成 java -jar 包装脚本）\n",
                 sw.jar->filename().string());
    } else if (sw.executables.empty() && sw.commands.empty()) {
      std::print("  · （未发现可执行文件或命令）\n");
    }
  }
}

void print_status(const Config& cfg, std::string_view config_path) {
  std::print("=== 已管理链接（{}） ===\n", config_path);
  if (cfg.entries.empty()) {
    std::print("（空）\n");
    return;
  }
  for (const auto& e : cfg.entries) {
    std::print("  {}/{}  ->  {}   [{}]", cfg.bin_dir, e.link, e.target, link_status(e, cfg));
    if (e.kind == LinkKind::Script) std::print("  (脚本)");
    std::print("  来自: {}\n", e.software);
  }
}

void print_add_result(const AddResult& result) {
  for (const auto& o : result.outcomes) {
    switch (o.status) {
      case AddStatus::Added: std::print("  已添加    {} -> {}\n", o.link, o.target); break;
      case AddStatus::Duplicate: std::print("  重复      {}（{}）\n", o.link, o.detail); break;
      case AddStatus::Conflict: std::print("  冲突      {}（{}）\n", o.link, o.detail); break;
      case AddStatus::Missing: std::print("  不存在    {}（{}）\n", o.link, o.detail); break;
    }
  }
}

void print_rebuild(const RebuildSummary& summary) {
  std::print("重建完成: 创建 {}，跳过 {}，保留文件 {}", summary.created, summary.skipped,
             summary.kept);
  if (summary.missing) std::print("，{} 个目标缺失", summary.missing);
  std::print("\n");
}

void print_sync(const SyncSummary& summary) {
  std::print("同步完成: 新建 {}，修复 {}，跳过 {}，保留文件 {}", summary.created,
             summary.repaired, summary.skipped, summary.kept);
  if (summary.orphan) std::print("，孤儿链接 {}", summary.orphan);
  if (summary.missing) std::print("，目标缺失 {}", summary.missing);
  std::print("\n");
}

}  // namespace om::ui

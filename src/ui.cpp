#include "ui.hpp"

#include <format>
#include <iostream>
#include <print>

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
      "  opt-manager add <软件> [exe...]  添加软件的可执行文件（默认全部）\n"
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
  if (!fs::exists(e.target, ec)) return "目标缺失";

  if (e.kind == LinkKind::Wrapper) {
    // Wrapper entries are regular shell scripts referencing the jar.
    const std::string content = fsutil::read_file(p);
    if (content.empty()) return "链接缺失";
    return content.find(e.target) != std::string::npos ? "正常" : "指向不一致";
  }

  if (fs::is_symlink(p, ec)) {
    const fs::path raw = fs::read_symlink(p, ec);
    const fs::path resolved = raw.is_absolute() ? raw : p.parent_path() / raw;
    std::error_code aec;
    const std::string a = fs::absolute(resolved, aec).lexically_normal().string();
    const std::string b = fs::absolute(e.target, aec).lexically_normal().string();
    return a == b ? "正常" : "指向不一致";
  }
  if (fs::exists(p, ec)) return "被普通文件占用";
  return "链接缺失";
}

void print_list(const Config& cfg, std::span<const Software> software) {
  std::print("=== /opt 软件一览（{}） ===\n", cfg.opt_dir);
  for (const auto& sw : software) {
    std::print("\n[{}]  {}\n", sw.name, sw.dir.string());
    if (!sw.executables.empty()) {
      for (const auto& exe : sw.executables) {
        const Entry* e = find_entry(cfg, exe.filename().string());
        std::print("  · {}", exe.filename().string());
        if (e) std::print("  -> {}/{} [已管理]", cfg.bin_dir, e->link);
        std::print("\n");
      }
    } else if (sw.jar) {
      std::print("  · 单个 jar: {}（可用 add 生成 java -jar 包装脚本）\n",
                 sw.jar->filename().string());
    } else {
      std::print("  · （未发现可执行文件）\n");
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
    if (e.kind == LinkKind::Wrapper) std::print("  (包装脚本)");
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
  std::print("重建完成: 创建 {} 个链接", summary.created);
  if (summary.missing) std::print("，{} 个目标缺失", summary.missing);
  std::print("\n");
}

void print_sync(const SyncSummary& summary) {
  std::print("同步完成: 新建 {}，修复 {}", summary.created, summary.repaired);
  if (summary.orphan) std::print("，孤儿链接 {}", summary.orphan);
  if (summary.missing) std::print("，目标缺失 {}", summary.missing);
  std::print("\n");
}

std::optional<std::string> prompt(std::string_view label) {
  std::print("{}", label);
  std::cout.flush();
  std::string line;
  if (!std::getline(std::cin, line)) return std::nullopt;  // EOF
  return line;
}

bool confirm(std::string_view label) {
  const auto answer = prompt(std::format("{} [y/N] ", label));
  return answer && (*answer == "y" || *answer == "Y");
}

}  // namespace om::ui

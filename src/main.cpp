// opt-manager — CLI entry point: subcommands plus an interactive REPL.
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "manager.hpp"

namespace {

using om::AddStatus;
using om::Manager;
using om::Software;

void print_usage(std::ostream& out) {
  out <<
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

std::string link_status(const om::Entry& e, const om::Manager& mgr) {
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::path p = fs::path(mgr.config().bin_dir) / e.link;
  if (!fs::exists(e.target, ec)) return "目标缺失";

  if (e.kind == "wrapper") {
    // Wrapper entries are regular shell scripts; verify they reference the jar.
    std::ifstream in(p);
    if (!in) return "链接缺失";
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    if (content.find(e.target) != std::string::npos) return "正常";
    return "指向不一致";
  }

  if (fs::is_symlink(p, ec)) {
    fs::path raw = fs::read_symlink(p, ec);
    fs::path resolved = raw.is_absolute() ? raw : (p.parent_path() / raw);
    std::error_code aec;
    std::string a = fs::absolute(resolved, aec).lexically_normal().string();
    std::string b = fs::absolute(e.target, aec).lexically_normal().string();
    if (a == b) return "正常";
    return "指向不一致";
  }
  if (fs::exists(p, ec)) return "被普通文件占用";
  return "链接缺失";
}

void print_list(const Manager& mgr) {
  std::cout << "=== /opt 软件一览（" << mgr.config().opt_dir << "） ===\n";
  for (const auto& sw : mgr.discover()) {
    std::cout << "\n[" << sw.name << "]  " << sw.dir.string() << "\n";
    if (!sw.executables.empty()) {
      for (const auto& exe : sw.executables) {
        const om::Entry* e = mgr.find_entry(exe.filename().string());
        std::cout << "  · " << exe.filename().string();
        if (e) std::cout << "  -> /opt/bin/" << e->link << " [已管理]";
        std::cout << "\n";
      }
    } else if (sw.jar) {
      std::cout << "  · 单个 jar: " << sw.jar->filename().string()
                << "（可用 add 生成 java -jar 包装脚本）\n";
    } else {
      std::cout << "  · （未发现可执行文件）\n";
    }
  }
}

void print_status(const Manager& mgr) {
  std::cout << "=== 已管理链接（" << mgr.config_path() << "） ===\n";
  if (mgr.config().entries.empty()) {
    std::cout << "（空）\n";
    return;
  }
  for (const auto& e : mgr.config().entries) {
    std::cout << "  /opt/bin/" << e.link << "  ->  " << e.target;
    std::cout << "   [" << link_status(e, mgr) << "]";
    if (e.kind == "wrapper") std::cout << "  (包装脚本)";
    std::cout << "  来自: " << e.software << "\n";
  }
}

// ---- Interactive REPL ------------------------------------------------------

std::string prompt(const std::string& label) {
  std::cout << label;
  std::cout.flush();
  std::string line;
  std::getline(std::cin, line);
  return line;
}

bool confirm(const std::string& label) {
  std::string a = prompt(label + " [y/N] ");
  return a == "y" || a == "Y";
}

void print_add_result(const om::AddResult& r) {
  for (const auto& o : r.outcomes) {
    switch (o.status) {
      case AddStatus::Added:
        std::cout << "  已添加    " << o.link << " -> " << o.target << "\n";
        break;
      case AddStatus::Duplicate:
        std::cout << "  重复      " << o.link << "（" << o.detail << "）\n";
        break;
      case AddStatus::Conflict:
        std::cout << "  冲突      " << o.link << "（" << o.detail << "）\n";
        break;
      case AddStatus::Missing:
        std::cout << "  不存在    " << o.link << "（" << o.detail << "）\n";
        break;
    }
  }
}

void repl(Manager& mgr) {
  std::cout << "opt-manager 交互模式（输入 help 查看命令，quit 退出）\n";
  while (true) {
    std::string line = prompt("opt> ");
    if (line.empty()) continue;
    std::istringstream ss(line);
    std::string cmd;
    ss >> cmd;

    if (cmd == "quit" || cmd == "exit" || cmd == "q") break;

    if (cmd == "help" || cmd == "?") {
      std::cout << "命令: list, status, add <软件> [exe...], remove <软件> [链接...],\n"
                   "      adopt, sync, rebuild, help, quit\n";
      continue;
    }

    if (cmd == "list" || cmd == "ls") {
      print_list(mgr);
      continue;
    }
    if (cmd == "status") {
      print_status(mgr);
      continue;
    }
    if (cmd == "adopt") {
      int n = mgr.adopt();
      std::cout << "已纳入管理 " << n << " 个链接\n";
      continue;
    }
    if (cmd == "sync") {
      mgr.sync();
      continue;
    }
    if (cmd == "rebuild") {
      if (confirm("将清空 /opt/bin 并从配置重建，确认？")) mgr.rebuild();
      continue;
    }
    if (cmd == "add") {
      std::string software;
      ss >> software;
      if (software.empty()) {
        std::cout << "用法: add <软件> [exe...]\n";
        continue;
      }
      std::vector<std::string> exes;
      std::string tok;
      while (ss >> tok) exes.push_back(tok);
      om::AddResult r = mgr.add(software, exes, /*force=*/false, /*interactive=*/true);
      print_add_result(r);
      continue;
    }
    if (cmd == "remove" || cmd == "rm") {
      std::string software;
      ss >> software;
      if (software.empty()) {
        std::cout << "用法: remove <软件> [链接...]\n";
        continue;
      }
      std::vector<std::string> links;
      std::string tok;
      while (ss >> tok) links.push_back(tok);
      int n = mgr.remove(software, links);
      std::cout << "已移除 " << n << " 个链接\n";
      continue;
    }
    std::cout << "未知命令: " << cmd << "（输入 help 查看）\n";
  }
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> args(argv + 1, argv + argc);

  // Parse global options.
  bool force = false;
  std::string config_path;
  std::string opt_dir, bin_dir;
  std::vector<std::string> positional;

  for (size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    if (a == "-h" || a == "--help") {
      print_usage(std::cout);
      return 0;
    } else if (a == "-y" || a == "--yes") {
      force = true;
    } else if (a == "--config") {
      if (i + 1 < args.size()) config_path = args[++i];
    } else if (a == "--opt") {
      if (i + 1 < args.size()) opt_dir = args[++i];
    } else if (a == "--bin") {
      if (i + 1 < args.size()) bin_dir = args[++i];
    } else if (!a.empty() && a[0] == '-') {
      std::cerr << "未知选项: " << a << "\n";
      return 2;
    } else {
      positional.push_back(a);
    }
  }

  Manager mgr(config_path.empty() ? Manager::default_config_path()
                                  : std::filesystem::path(config_path));
  mgr.load();
  if (!opt_dir.empty()) mgr.config().opt_dir = opt_dir;
  if (!bin_dir.empty()) mgr.config().bin_dir = bin_dir;

  if (positional.empty()) {
    repl(mgr);
    return 0;
  }

  const std::string& cmd = positional[0];

  if (cmd == "list" || cmd == "ls") {
    print_list(mgr);
  } else if (cmd == "status") {
    print_status(mgr);
  } else if (cmd == "add") {
    if (positional.size() < 2) {
      std::cerr << "用法: opt-manager add <软件> [exe...]\n";
      return 2;
    }
    std::vector<std::string> exes(positional.begin() + 2, positional.end());
    om::AddResult r = mgr.add(positional[1], exes, force, /*interactive=*/false);
    print_add_result(r);
    if (!r.ok() && !force) return 1;
  } else if (cmd == "remove" || cmd == "rm") {
    if (positional.size() < 2) {
      std::cerr << "用法: opt-manager remove <软件> [链接...]\n";
      return 2;
    }
    std::vector<std::string> links(positional.begin() + 2, positional.end());
    std::cout << "已移除 " << mgr.remove(positional[1], links) << " 个链接\n";
  } else if (cmd == "adopt") {
    std::cout << "已纳入管理 " << mgr.adopt() << " 个链接\n";
  } else if (cmd == "sync") {
    mgr.sync();
  } else if (cmd == "rebuild") {
    if (!force && !confirm("将清空 /opt/bin 并从配置重建，确认？")) return 1;
    mgr.rebuild();
  } else {
    std::cerr << "未知命令: " << cmd << "\n";
    print_usage(std::cerr);
    return 2;
  }
  return 0;
}

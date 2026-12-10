#include "repl.hpp"

#include <print>
#include <sstream>
#include <string>
#include <vector>

#include "manager.hpp"
#include "ui.hpp"

namespace om::repl {

namespace {

void print_help() {
  std::print("命令: list, status, add <软件> [exe...], remove <软件> [链接...],\n"
             "      adopt, sync, rebuild, help, quit\n");
}

// Interactive confirm callback for add() conflicts.
bool confirm_conflict(std::string_view detail) {
  std::print("冲突: {}\n", detail);
  return ui::confirm("是否覆盖?");
}

}  // namespace

void run(Manager& mgr) {
  std::print("opt-manager 交互模式（输入 help 查看命令，quit 退出）\n");
  while (true) {
    const auto line = ui::prompt("opt> ");
    if (!line) break;  // EOF
    if (line->empty()) continue;

    std::istringstream ss(*line);
    std::string cmd;
    ss >> cmd;

    if (cmd == "quit" || cmd == "exit" || cmd == "q") break;

    if (cmd == "help" || cmd == "?") {
      print_help();
      continue;
    }
    if (cmd == "list" || cmd == "ls") {
      ui::print_list(mgr.config(), mgr.discover());
      continue;
    }
    if (cmd == "status") {
      ui::print_status(mgr.config(), mgr.config_path().string());
      continue;
    }
    if (cmd == "adopt") {
      std::print("已纳入管理 {} 个链接\n", mgr.adopt());
      continue;
    }
    if (cmd == "sync") {
      ui::print_sync(mgr.sync());
      continue;
    }
    if (cmd == "rebuild") {
      if (ui::confirm("将清空 /opt/bin 并从配置重建，确认？")) ui::print_rebuild(mgr.rebuild());
      continue;
    }
    if (cmd == "add") {
      std::string software;
      ss >> software;
      if (software.empty()) {
        std::print("用法: add <软件> [exe...]\n");
        continue;
      }
      std::vector<std::string> exes;
      for (std::string t; ss >> t;) exes.push_back(std::move(t));
      ui::print_add_result(mgr.add(software, exes, /*force=*/false, confirm_conflict));
      continue;
    }
    if (cmd == "remove" || cmd == "rm") {
      std::string software;
      ss >> software;
      if (software.empty()) {
        std::print("用法: remove <软件> [链接...]\n");
        continue;
      }
      std::vector<std::string> links;
      for (std::string t; ss >> t;) links.push_back(std::move(t));
      std::print("已移除 {} 个链接\n", mgr.remove(software, links));
      continue;
    }
    std::print("未知命令: {}（输入 help 查看）\n", cmd);
  }
}

}  // namespace om::repl

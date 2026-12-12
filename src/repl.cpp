#include "repl.hpp"

#include <optional>
#include <print>
#include <sstream>
#include <string>
#include <vector>

#include "manager.hpp"
#include "ui.hpp"

namespace om::repl {

namespace {

void print_help() {
  std::print("命令: list, status, add <软件> [名称...], remove <软件> [链接...],\n"
             "      adopt, sync, rebuild, help, quit\n");
}

// Interactive conflict resolution: overwrite / skip / rename.
ConflictAction resolve_conflict(line_edit::Editor& editor, std::string_view detail) {
  std::print("冲突: {}\n", detail);
  while (true) {
    auto answer = editor.read("  [y]覆盖  [n]跳过  [r]重命名  (默认 n): ");
    if (!answer) return ConflictAction::Skip;  // EOF
    if (answer->empty() || (*answer)[0] == 'n' || (*answer)[0] == 'N')
      return ConflictAction::Skip;
    if ((*answer)[0] == 'y' || (*answer)[0] == 'Y') return ConflictAction::Overwrite;
    if ((*answer)[0] == 'r' || (*answer)[0] == 'R') return ConflictAction::Rename;
    std::print("  请输入 y / n / r\n");
  }
}

std::optional<std::string> ask_rename(line_edit::Editor& editor) {
  auto name = editor.read("  新链接名: ");
  if (!name || name->empty()) return std::nullopt;
  return name;
}

}  // namespace

void run(Manager& mgr, line_edit::Editor& editor) {
  std::print("opt-manager 交互模式（输入 help 查看命令，Ctrl-D 或 quit 退出）\n");
  while (true) {
    const auto line = editor.read("opt> ");
    if (!line) break;  // EOF
    if (line->empty()) continue;
    editor.add_history(*line);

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
      auto answer = editor.read("将清空 /opt/bin 并从配置重建，确认? [y/N] ");
      if (answer && (*answer == "y" || *answer == "Y")) ui::print_rebuild(mgr.rebuild());
      continue;
    }
    if (cmd == "add") {
      std::string software;
      ss >> software;
      if (software.empty()) {
        std::print("用法: add <软件> [名称...]\n");
        continue;
      }
      std::vector<std::string> names;
      for (std::string t; ss >> t;) names.push_back(std::move(t));

      ResolveFn resolve = [&](std::string_view d) { return resolve_conflict(editor, d); };
      RenameFn rename = [&]() { return ask_rename(editor); };
      ui::print_add_result(mgr.add(software, names, /*force=*/false, resolve, rename));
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

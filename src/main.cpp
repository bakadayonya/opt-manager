// opt-manager — thin entry point: parse args, dispatch to a command or REPL.
#include <iostream>
#include <print>
#include <string>
#include <string_view>
#include <vector>

#include "cli.hpp"
#include "config.hpp"
#include "manager.hpp"
#include "repl.hpp"
#include "ui.hpp"

namespace {

using om::cli::Options;
using om::Manager;

namespace ui = om::ui;

int run_command(Manager& mgr, const Options& opts) {
  const auto& pos = opts.positional;
  const std::string& cmd = pos[0];

  if (cmd == "list" || cmd == "ls") {
    ui::print_list(mgr.config(), mgr.discover());
  } else if (cmd == "status") {
    ui::print_status(mgr.config(), mgr.config_path().string());
  } else if (cmd == "add") {
    if (pos.size() < 2) {
      std::print(std::cerr, "用法: opt-manager add <软件> [exe...]\n");
      return 2;
    }
    std::vector<std::string> exes(pos.begin() + 2, pos.end());
    const om::AddResult r = mgr.add(pos[1], exes, opts.force, /*confirm=*/{});
    ui::print_add_result(r);
    if (!r.ok() && !opts.force) return 1;
  } else if (cmd == "remove" || cmd == "rm") {
    if (pos.size() < 2) {
      std::print(std::cerr, "用法: opt-manager remove <软件> [链接...]\n");
      return 2;
    }
    std::vector<std::string> links(pos.begin() + 2, pos.end());
    std::print("已移除 {} 个链接\n", mgr.remove(pos[1], links));
  } else if (cmd == "adopt") {
    std::print("已纳入管理 {} 个链接\n", mgr.adopt());
  } else if (cmd == "sync") {
    ui::print_sync(mgr.sync());
  } else if (cmd == "rebuild") {
    if (!opts.force && !ui::confirm("将清空 /opt/bin 并从配置重建，确认？")) return 1;
    ui::print_rebuild(mgr.rebuild());
  } else {
    std::print(std::cerr, "未知命令: {}\n", cmd);
    std::print(std::cerr, "{}", ui::usage());
    return 2;
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string_view> args;
  args.reserve(static_cast<size_t>(argc > 0 ? argc - 1 : 0));
  for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);

  auto opts = om::cli::parse(args);
  if (!opts) {
    std::print(std::cerr, "{}\n", opts.error());
    return 2;
  }
  if (opts->show_help) {
    std::print("{}", ui::usage());
    return 0;
  }

  Manager mgr(opts->config_path.value_or(om::config::default_path()));
  mgr.load();
  if (opts->opt_dir) mgr.config().opt_dir = *opts->opt_dir;
  if (opts->bin_dir) mgr.config().bin_dir = *opts->bin_dir;

  if (opts->positional.empty()) {
    om::repl::run(mgr);
    return 0;
  }
  return run_command(mgr, *opts);
}

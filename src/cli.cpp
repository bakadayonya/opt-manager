#include "cli.hpp"

#include <format>

namespace om::cli {

std::expected<Options, std::string> parse(std::span<const std::string_view> args) {
  Options opts;
  auto value_of = [&](size_t& i, std::string_view opt) -> std::expected<std::string, std::string> {
    if (i + 1 >= args.size()) return std::unexpected(std::format("选项 {} 缺少参数", opt));
    return std::string(args[++i]);
  };

  for (size_t i = 0; i < args.size(); ++i) {
    const std::string_view a = args[i];
    if (a == "-h" || a == "--help") {
      opts.show_help = true;
      return opts;
    }
    if (a == "-y" || a == "--yes") {
      opts.force = true;
      continue;
    }
    if (a == "--config" || a == "--opt" || a == "--bin") {
      auto v = value_of(i, a);
      if (!v) return std::unexpected(v.error());
      if (a == "--config") opts.config_path = fs::path(*v);
      else if (a == "--opt") opts.opt_dir = *v;
      else opts.bin_dir = *v;
      continue;
    }
    if (!a.empty() && a[0] == '-') {
      return std::unexpected(std::format("未知选项: {}", a));
    }
    opts.positional.emplace_back(a);
  }
  return opts;
}

}  // namespace om::cli

// opt-manager — command-line argument parsing.
#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace om::cli {

struct Options {
  bool force = false;
  bool show_help = false;
  std::optional<fs::path> config_path;
  std::optional<std::string> opt_dir;
  std::optional<std::string> bin_dir;
  std::vector<std::string> positional;
};

// Parse argv. Returns Options, or an error message for unknown options /
// missing option values.
[[nodiscard]] std::expected<Options, std::string> parse(
    std::span<const std::string_view> args);

}  // namespace om::cli

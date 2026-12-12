// opt-manager — filesystem utilities.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "model.hpp"

namespace fs = std::filesystem;

namespace om::fsutil {

// Absolute, lexically-normalized path string (for comparison).
[[nodiscard]] std::string normalized(const fs::path& p);

[[nodiscard]] bool has_exec_bit(const fs::path& p);
[[nodiscard]] bool is_hidden(const fs::path& p);
[[nodiscard]] bool has_suffix_ci(std::string_view s, std::string_view suffix);

// Executable candidates (regular files with exec bit, or symlinks), excluding
// scripts for other OSes and hidden files, sorted by path.
[[nodiscard]] std::vector<fs::path> collect_executables(const fs::path& dir);

// The single .jar in a directory, if exactly one exists.
[[nodiscard]] std::optional<fs::path> find_single_jar(const fs::path& dir);

// Resolve what a symlink points to, as a normalized absolute string.
[[nodiscard]] std::string resolve_symlink(const fs::path& link);

// Does the on-disk link (symlink or wrapper script) match this entry?
[[nodiscard]] bool link_matches(const fs::path& link_path, const Entry& e);

// Read a whole regular file into a string.
[[nodiscard]] std::string read_file(const fs::path& path);

// POSIX shell single-quote a token (only when necessary).
[[nodiscard]] std::string shell_quote(std::string_view token);

// Render the full wrapper script body for an argv prefix:
//   #!/bin/sh\n\nexec <argv...> "$@"
[[nodiscard]] std::string render_script(const std::vector<std::string>& argv);

}  // namespace om::fsutil

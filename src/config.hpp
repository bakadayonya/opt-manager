// opt-manager — config file loading/saving (JSON persistence).
#pragma once

#include <filesystem>
#include <expected>
#include <string>

#include "model.hpp"

namespace om::config {

// Default config path (~/.config/opt-manager/config.json, honoring XDG).
[[nodiscard]] fs::path default_path();

// Load config; missing file yields defaults, malformed file yields an error.
[[nodiscard]] std::expected<Config, std::string> load(const fs::path& path);

// Persist config to JSON.
[[nodiscard]] std::expected<void, std::string> save(const Config& cfg,
                                                    const fs::path& path);

}  // namespace om::config

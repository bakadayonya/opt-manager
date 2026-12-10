// opt-manager — console output formatting (std::print / std::format).
#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "model.hpp"

namespace om::ui {

// Help text.
[[nodiscard]] std::string usage();

// Human-readable health of a single managed link.
[[nodiscard]] std::string link_status(const Entry& e, const Config& cfg);

void print_list(const Config& cfg, std::span<const Software> software);
void print_status(const Config& cfg, std::string_view config_path);
void print_add_result(const AddResult& result);
void print_rebuild(const RebuildSummary& summary);
void print_sync(const SyncSummary& summary);

// Interactive prompt helpers. prompt() returns std::nullopt on EOF.
[[nodiscard]] std::optional<std::string> prompt(std::string_view label);
[[nodiscard]] bool confirm(std::string_view label);

}  // namespace om::ui

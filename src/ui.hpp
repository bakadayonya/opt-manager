// opt-manager — console output formatting (std::print / std::format).
#pragma once

#include <span>
#include <string>
#include <string_view>

#include "model.hpp"

namespace om::ui {

// Help text.
[[nodiscard]] std::string usage();

// Human-readable health of a single managed link.
[[nodiscard]] std::string link_status(const Entry& e, const Config& cfg);

// Print software list with executables, script commands, and name conflicts
// (a name provided by more than one software package is annotated).
void print_list(const Config& cfg, std::span<const Software> software);

void print_status(const Config& cfg, std::string_view config_path);
void print_add_result(const AddResult& result);
void print_rebuild(const RebuildSummary& summary);
void print_sync(const SyncSummary& summary);

}  // namespace om::ui

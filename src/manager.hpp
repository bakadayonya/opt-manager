// opt-manager — core manager: discover /opt software, link executables into
// /opt/bin, and persist the mapping via config.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "config.hpp"
#include "model.hpp"

namespace fs = std::filesystem;

namespace om {

// How to resolve a name conflict when adding a link.
enum class ConflictAction { Skip, Overwrite, Rename };

// Callback invoked when add() hits a conflict; returns the chosen action.
using ResolveFn = std::function<ConflictAction(std::string_view detail)>;
// Callback for a new link name (Rename action); nullopt cancels the add.
using RenameFn = std::function<std::optional<std::string>()>;

class Manager {
 public:
  explicit Manager(fs::path config_path);

  [[nodiscard]] const fs::path& config_path() const noexcept { return config_path_; }

  // Load config from disk (malformed files fall back to defaults).
  void load();
  void save() const;

  [[nodiscard]] const Config& config() const noexcept { return config_; }
  [[nodiscard]] Config& config() noexcept { return config_; }

  // Discovery: software directories under opt_dir with their executables.
  [[nodiscard]] std::vector<Software> discover() const;
  [[nodiscard]] std::optional<Software> find_software(std::string_view name) const;

  // Add executables/commands of `software` to bin_dir. Empty exe_names adds
  // all. `force` overwrites conflicts; otherwise `resolve`/`rename` are used.
  AddResult add(std::string_view software, std::span<const std::string> exe_names,
                bool force, const ResolveFn& resolve = {}, const RenameFn& rename = {});

  // Remove links for a software (or specific link names). Returns count removed.
  int remove(std::string_view software, std::span<const std::string> links);

  // Adopt pre-existing symlinks in bin_dir into config. Returns count adopted.
  int adopt();

  // Rebuild: clear bin_dir and recreate all entries from config.
  RebuildSummary rebuild();

  // Sync: repair missing links, report stale targets and orphan links.
  SyncSummary sync();

 private:
  fs::path config_path_;
  Config config_;

  AddOutcome add_one(const Entry& e, bool force, const ResolveFn& resolve,
                     const RenameFn& rename);
};

}  // namespace om

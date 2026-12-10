// opt-manager — core manager: discover /opt software, link executables into
// /opt/bin, and persist the mapping to a JSON config file.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "json.hpp"

namespace fs = std::filesystem;

namespace om {

struct Entry {
  std::string link;       // link name inside bin_dir
  std::string target;     // absolute target path (executable, or jar for wrapper)
  std::string software;   // source software directory name under opt_dir
  std::string kind{"symlink"};  // "symlink" | "wrapper"
};

struct Config {
  int version = 1;
  std::string opt_dir = "/opt";
  std::string bin_dir = "/opt/bin";
  std::vector<Entry> entries;
};

// A software directory discovered under opt_dir, with its candidate executables.
struct Software {
  std::string name;                 // directory name (e.g. "jadx")
  fs::path dir;                     // absolute directory
  std::vector<fs::path> executables;  // absolute paths, basename = default link
  std::optional<fs::path> jar;      // single jar for wrapper generation
};

// Outcome of adding one executable.
enum class AddStatus {
  Added,       // created a new link and recorded it
  Duplicate,   // already linked to the same target
  Conflict,    // link name taken by another target / existing file
  Missing,     // executable does not exist
};

struct AddOutcome {
  AddStatus status;
  std::string link;
  std::string target;
  std::string detail;  // extra info, e.g. what the conflicting link points to
};

// Overall result of an add operation (multiple executables).
struct AddResult {
  std::vector<AddOutcome> outcomes;
  bool changed = false;

  [[nodiscard]] bool ok() const {
    for (const auto& o : outcomes)
      if (o.status == AddStatus::Conflict || o.status == AddStatus::Missing)
        return false;
    return true;
  }
};

class Manager {
 public:
  explicit Manager(fs::path config_path = default_config_path());

  static fs::path default_config_path();
  const fs::path& config_path() const { return config_path_; }

  // Load/save config from JSON.
  void load();
  void save() const;

  const Config& config() const { return config_; }
  Config& config() { return config_; }

  // Discovery: list software directories under opt_dir with executables.
  std::vector<Software> discover() const;
  std::optional<Software> find_software(const std::string& name) const;

  // Look up an existing config entry by link name.
  const Entry* find_entry(const std::string& link) const;

  // Add executables of `software` to bin_dir. If `exe_names` empty, add all.
  // `force` overwrites conflicts; `interactive` prompts per conflict.
  AddResult add(const std::string& software, const std::vector<std::string>& exe_names,
                bool force, bool interactive);

  // Remove links for a software (or specific link names). Returns number removed.
  int remove(const std::string& software, const std::vector<std::string>& links);

  // Adopt pre-existing symlinks in bin_dir into config (preserve link names).
  int adopt();

  // Rebuild: clear bin_dir and recreate all entries from config.
  void rebuild();

  // Sync: repair missing links, report stale targets and orphan links.
  void sync();

 private:
  fs::path config_path_;
  Config config_;

  void load_from(const fs::path& path);
  Entry* find_entry(const std::string& link);
  bool remove_entry(const std::string& link);

  // Create a single link, handling duplicate/conflict detection.
  AddOutcome add_one(const Entry& e, bool force, bool interactive);
  AddOutcome add_wrapper(const Software& sw, bool force, bool interactive);

  fs::path link_path_for(const std::string& link) const {
    return fs::path(config_.bin_dir) / link;
  }
};

}  // namespace om

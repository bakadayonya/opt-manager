// opt-manager — domain model types shared across the codebase.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace om {

// Kind of link materialized in bin_dir.
enum class LinkKind : std::uint8_t { Symlink, Wrapper };

[[nodiscard]] std::string_view to_string(LinkKind kind) noexcept;
[[nodiscard]] LinkKind link_kind_from(std::string_view s) noexcept;

// One managed link: `link` inside bin_dir -> `target` under opt_dir.
struct Entry {
  std::string link;
  std::string target;
  std::string software;
  LinkKind kind = LinkKind::Symlink;

  auto operator<=>(const Entry&) const = default;
};

struct Config {
  int version = 1;
  std::string opt_dir = "/opt";
  std::string bin_dir = "/opt/bin";
  std::vector<Entry> entries;
};

// A software directory discovered under opt_dir.
struct Software {
  std::string name;
  fs::path dir;
  std::vector<fs::path> executables;
  std::optional<fs::path> jar;  // single jar -> generate a java -jar wrapper
};

// Outcome of adding a single executable.
enum class AddStatus { Added, Duplicate, Conflict, Missing };

struct AddOutcome {
  AddStatus status;
  std::string link;
  std::string target;
  std::string detail;
};

struct AddResult {
  std::vector<AddOutcome> outcomes;

  [[nodiscard]] bool ok() const;
};

// Look up a config entry by link name (const / mutable overloads).
[[nodiscard]] const Entry* find_entry(const Config& cfg, std::string_view link);
[[nodiscard]] Entry* find_entry(Config& cfg, std::string_view link);

// Absolute path of a link inside bin_dir.
[[nodiscard]] fs::path link_path(const Config& cfg, std::string_view link);

// Summary for rebuild/sync operations (reported by the UI layer).
struct RebuildSummary {
  int created = 0;
  int missing = 0;
};

struct SyncSummary {
  int created = 0;
  int repaired = 0;
  int orphan = 0;
  int missing = 0;
};

}  // namespace om

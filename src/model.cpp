#include "model.hpp"

#include <algorithm>

namespace om {

std::string_view to_string(LinkKind kind) noexcept {
  switch (kind) {
    case LinkKind::Symlink: return "symlink";
    case LinkKind::Script: return "script";
  }
  return "symlink";
}

LinkKind link_kind_from(std::string_view s) noexcept {
  // "wrapper" is the legacy name for the old java -jar script kind.
  if (s == "script" || s == "wrapper") return LinkKind::Script;
  return LinkKind::Symlink;
}

bool AddResult::ok() const {
  return std::none_of(outcomes.begin(), outcomes.end(), [](const AddOutcome& o) {
    return o.status == AddStatus::Conflict || o.status == AddStatus::Missing;
  });
}

const Entry* find_entry(const Config& cfg, std::string_view link) {
  auto it = std::find_if(cfg.entries.begin(), cfg.entries.end(),
                         [&](const Entry& e) { return e.link == link; });
  return it == cfg.entries.end() ? nullptr : &*it;
}

Entry* find_entry(Config& cfg, std::string_view link) {
  auto it = std::find_if(cfg.entries.begin(), cfg.entries.end(),
                         [&](const Entry& e) { return e.link == link; });
  return it == cfg.entries.end() ? nullptr : &*it;
}

fs::path link_path(const Config& cfg, std::string_view link) {
  return fs::path(cfg.bin_dir) / link;
}

}  // namespace om

// opt-manager — minimal readline-style line editor.
//
// Provides raw-terminal editing when stdin is a TTY: cursor movement with
// arrow keys (^[[A/B/C/D), Home/End, and command history (Up/Down). When stdin
// is not a TTY it falls back to std::getline, so piped input still works.
//
// Ctrl-D on an empty line signals EOF (read() returns std::nullopt).
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace om::line_edit {

class Editor {
 public:
  Editor();
  ~Editor();

  Editor(const Editor&) = delete;
  Editor& operator=(const Editor&) = delete;
  Editor(Editor&&) = delete;
  Editor& operator=(Editor&&) = delete;

  // Read one edited line. Returns std::nullopt on EOF (Ctrl-D on empty line).
  std::optional<std::string> read(std::string_view prompt);

  // Command history (oldest first, newest last). Read-only access plus add.
  void add_history(std::string_view line);
  [[nodiscard]] const std::vector<std::string>& history() const noexcept;

  // Persist history to / restore from a file (one entry per line). Best effort.
  void load_history(const std::string& path);
  void save_history(const std::string& path) const;

 private:
  class Impl;
  Impl* impl_;
};

}  // namespace om::line_edit

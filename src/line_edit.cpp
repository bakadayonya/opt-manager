#include "line_edit.hpp"

#include <cctype>
#include <cstdio>

#include <fstream>
#include <iostream>
#include <string>

#if defined(__unix__) || defined(__APPLE__)
#  include <poll.h>
#  include <termios.h>
#  include <unistd.h>
#endif

namespace om::line_edit {

namespace {

constexpr int kEscapeTimeoutMs = 40;
constexpr size_t kHistoryCap = 500;

// Emit raw bytes to stdout (works in raw terminal mode).
void emit(std::string_view s) {
  ::fwrite(s.data(), 1, s.size(), stdout);
  ::fflush(stdout);
}

bool has_tty() {
#if defined(__unix__) || defined(__APPLE__)
  return ::isatty(STDIN_FILENO) == 1 && ::isatty(STDOUT_FILENO) == 1;
#else
  return false;
#endif
}

}  // namespace

class Editor::Impl {
 public:
  Impl() {
#if defined(__unix__) || defined(__APPLE__)
    ::tcgetattr(STDIN_FILENO, &saved_);
#endif
  }

  ~Impl() { restore(); }

  // Enter raw mode for reading one line. Returns false if unsupported.
  bool enter_raw() {
#if defined(__unix__) || defined(__APPLE__)
    termios raw = saved_;
    raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
    raw.c_iflag &= ~static_cast<tcflag_t>(IXON | ICRNL);
    raw.c_oflag &= ~static_cast<tcflag_t>(OPOST);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) {
      raw_ = true;
      return true;
    }
#endif
    return false;
  }

  // Restore the terminal to its original (cooked) mode.
  void restore() {
#if defined(__unix__) || defined(__APPLE__)
    if (raw_) {
      ::tcsetattr(STDIN_FILENO, TCSANOW, &saved_);
      raw_ = false;
    }
#endif
  }

  // ---- History ----
  void add_history(std::string_view line) {
    if (line.empty()) return;
    if (!history_.empty() && history_.back() == line) return;  // dedup consecutive
    history_.emplace_back(line);
    if (history_.size() > kHistoryCap) history_.erase(history_.begin());
  }
  const std::vector<std::string>& history() const { return history_; }

  void load_history(const std::string& path) {
    std::ifstream in(path);
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) add_history(line);
  }

  void save_history(const std::string& path) const {
    std::ofstream out(path);
    if (!out) return;
    for (const auto& line : history_) out << line << '\n';
  }

  // ---- Line reading ----
  std::optional<std::string> read(std::string_view prompt) {
    if (!has_tty()) return read_fallback(prompt);
    return read_interactive(prompt);
  }

 private:
  // Read one byte; return false on EOF.
  bool read_byte(char& c) {
    unsigned char b = 0;
    const ssize_t n = ::read(STDIN_FILENO, &b, 1);
    if (n <= 0) return false;
    c = static_cast<char>(b);
    return true;
  }

  // Peek whether more input is available (for escape sequences).
  bool input_pending() {
#if defined(__unix__) || defined(__APPLE__)
    pollfd pfd{STDIN_FILENO, POLLIN, 0};
    return ::poll(&pfd, 1, kEscapeTimeoutMs) > 0;
#else
    return false;
#endif
  }

  std::optional<std::string> read_fallback(std::string_view prompt) {
    emit(prompt);
    std::string line;
    if (!std::getline(std::cin, line)) return std::nullopt;
    return line;
  }

  std::optional<std::string> read_interactive(std::string_view prompt) {
    // Raw mode only for the duration of this call: restore on every exit path.
    struct RawGuard {
      Impl& impl;
      explicit RawGuard(Impl& i) : impl(i) { impl.enter_raw(); }
      ~RawGuard() { impl.restore(); }
    } guard(*this);

    std::string line;      // current line buffer
    size_t cursor = 0;     // cursor index into `line`
    size_t hist_idx = history_.size();  // size() == "not navigating"
    std::string saved;     // line saved while navigating history

    const auto redraw = [&]() {
      emit("\r\x1b[K");
      emit(prompt);
      emit(line);
      if (cursor < line.size()) {
        emit("\x1b[" + std::to_string(line.size() - cursor) + "D");
      }
    };
    const auto set_line = [&](std::string_view text) {
      line.assign(text);
      cursor = line.size();
      redraw();
    };

    emit(prompt);

    while (true) {
      char c = 0;
      if (!read_byte(c)) return std::nullopt;

      if (c == '\n' || c == '\r') {
        emit("\r\n");
        if (!line.empty()) add_history(line);
        return line;
      }

      if (c == 0x04) {  // Ctrl-D
        if (line.empty()) {
          emit("\r\n");
          return std::nullopt;  // EOF
        }
        if (cursor < line.size()) {
          line.erase(cursor, 1);
          redraw();
        }
        continue;
      }

      if (c == 0x03) {  // Ctrl-C: cancel line
        line.clear();
        cursor = 0;
        hist_idx = history_.size();
        saved.clear();
        emit("\r\n");
        emit(prompt);
        continue;
      }

      if (c == 0x1b) {  // ESC: parse escape sequence
        if (!input_pending()) continue;  // lone ESC: ignore
        char b = 0;
        if (!read_byte(b)) continue;
        if (b == '[') {
          char d = 0;
          if (!read_byte(d)) continue;
          switch (d) {
            case 'A':  // Up
              if (!history_.empty() && hist_idx > 0) {
                if (hist_idx == history_.size()) saved = line;
                --hist_idx;
                set_line(history_[hist_idx]);
              }
              break;
            case 'B':  // Down
              if (hist_idx < history_.size()) {
                ++hist_idx;
                set_line(hist_idx == history_.size() ? saved : history_[hist_idx]);
              }
              break;
            case 'C':  // Right
              if (cursor < line.size()) {
                ++cursor;
                emit("\x1b[C");
              }
              break;
            case 'D':  // Left
              if (cursor > 0) {
                --cursor;
                emit("\x1b[D");
              }
              break;
            case 'H':  // Home
              cursor = 0;
              redraw();
              break;
            case 'F':  // End
              cursor = line.size();
              redraw();
              break;
            case '3': {  // Delete: ^[[3~
              char tilde = 0;
              if (input_pending() && read_byte(tilde) && tilde == '~' &&
                  cursor < line.size()) {
                line.erase(cursor, 1);
                redraw();
              }
              break;
            }
            case '1':
            case '7': {  // Home: ^[[1~ / ^[[7~
              char tilde = 0;
              if (input_pending() && read_byte(tilde) && tilde == '~') {
                cursor = 0;
                redraw();
              }
              break;
            }
            case '4':
            case '8': {  // End: ^[[4~ / ^[[8~
              char tilde = 0;
              if (input_pending() && read_byte(tilde) && tilde == '~') {
                cursor = line.size();
                redraw();
              }
              break;
            }
            default: break;
          }
        } else if (b == 'O') {
          char d = 0;
          if (!read_byte(d)) continue;
          if (d == 'H') { cursor = 0; redraw(); }
          else if (d == 'F') { cursor = line.size(); redraw(); }
        }
        continue;
      }

      if (c == 0x7f || c == 0x08) {  // Backspace
        if (cursor > 0) {
          line.erase(cursor - 1, 1);
          --cursor;
          redraw();
        }
        continue;
      }

      if (c == 0x01) { cursor = 0; redraw(); continue; }          // Ctrl-A: home
      if (c == 0x05) { cursor = line.size(); redraw(); continue; } // Ctrl-E: end
      if (c == 0x0b) { line.erase(cursor); redraw(); continue; }   // Ctrl-K: kill to end
      if (c == 0x15) { line.erase(0, cursor); cursor = 0; redraw(); continue; }  // Ctrl-U
      if (c == 0x17) {  // Ctrl-W: delete word before cursor
        const size_t end = cursor;
        while (cursor > 0 && std::isspace(static_cast<unsigned char>(line[cursor - 1])))
          --cursor;
        while (cursor > 0 && !std::isspace(static_cast<unsigned char>(line[cursor - 1])))
          --cursor;
        line.erase(cursor, end - cursor);
        redraw();
        continue;
      }
      if (c == 0x0c) { emit("\x1b[2J\x1b[H"); redraw(); continue; }  // Ctrl-L

      // Printable byte: insert at cursor.
      if (static_cast<unsigned char>(c) >= 0x20) {
        line.insert(cursor, 1, c);
        ++cursor;
        redraw();
      }
    }
  }

#if defined(__unix__) || defined(__APPLE__)
  termios saved_{};
#endif
  bool raw_ = false;
  std::vector<std::string> history_;
};

Editor::Editor() : impl_(new Impl()) {}
Editor::~Editor() { delete impl_; }

void Editor::add_history(std::string_view line) { impl_->add_history(line); }

const std::vector<std::string>& Editor::history() const noexcept {
  return impl_->history();
}

void Editor::load_history(const std::string& path) { impl_->load_history(path); }
void Editor::save_history(const std::string& path) const { impl_->save_history(path); }

std::optional<std::string> Editor::read(std::string_view prompt) {
  return impl_->read(prompt);
}

}  // namespace om::line_edit

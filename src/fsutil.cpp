#include "fsutil.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <system_error>

namespace om::fsutil {

std::string normalized(const fs::path& p) {
  std::error_code ec;
  fs::path a = fs::absolute(p, ec);
  if (ec) a = p;
  return a.lexically_normal().string();
}

bool has_exec_bit(const fs::path& p) {
  std::error_code ec;
  const auto st = fs::status(p, ec);
  if (ec) return false;
  const auto perms = st.permissions();
  return (perms & (fs::perms::owner_exec | fs::perms::group_exec |
                   fs::perms::others_exec)) != fs::perms::none;
}

bool is_hidden(const fs::path& p) {
  const std::string n = p.filename().string();
  return !n.empty() && n[0] == '.';
}

bool has_suffix_ci(std::string_view s, std::string_view suffix) {
  if (s.size() < suffix.size()) return false;
  const std::string_view tail = s.substr(s.size() - suffix.size());
  return std::ranges::equal(
      tail, suffix, [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) ==
               std::tolower(static_cast<unsigned char>(b));
      });
}

std::vector<fs::path> collect_executables(const fs::path& dir) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path p = it->path();
    if (is_hidden(p)) continue;

    const std::string name = p.filename().string();
    if (has_suffix_ci(name, ".bat") || has_suffix_ci(name, ".cmd") ||
        has_suffix_ci(name, ".exe"))
      continue;

    std::error_code st_ec;
    if (fs::is_symlink(p, st_ec)) {
      out.push_back(p);
    } else if (fs::is_regular_file(p, st_ec) && has_exec_bit(p)) {
      out.push_back(p);
    }
  }
  std::ranges::sort(out);
  return out;
}

std::optional<fs::path> find_single_jar(const fs::path& dir) {
  std::optional<fs::path> jar;
  std::error_code ec;
  for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator();
       ++it) {
    const fs::path p = it->path();
    if (has_suffix_ci(p.filename().string(), ".jar")) {
      if (jar) return std::nullopt;  // more than one jar -> ambiguous
      jar = p;
    }
  }
  return jar;
}

std::string resolve_symlink(const fs::path& link) {
  std::error_code ec;
  fs::path t = fs::read_symlink(link, ec);
  if (ec) return {};
  if (t.is_relative()) t = link.parent_path() / t;
  return normalized(t);
}

bool link_matches(const fs::path& link_path, const Entry& e) {
  std::error_code ec;
  if (e.kind == LinkKind::Wrapper) {
    if (!fs::is_regular_file(link_path, ec)) return false;
    const std::string content = read_file(link_path);
    return content.find(e.target) != std::string::npos;
  }
  if (!fs::is_symlink(link_path, ec)) return false;
  return resolve_symlink(link_path) == normalized(e.target);
}

std::string read_file(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

}  // namespace om::fsutil

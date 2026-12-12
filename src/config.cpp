#include "config.hpp"

#include <cstdlib>
#include <fstream>
#include <system_error>

#include "json.hpp"

namespace om::config {

namespace {

Config from_json(const om::json::Value& root) {
  Config cfg;
  if (const auto v = root.get_int("version")) cfg.version = static_cast<int>(*v);
  if (const auto v = root.get_string("opt_dir")) cfg.opt_dir = *v;
  if (const auto v = root.get_string("bin_dir")) cfg.bin_dir = *v;

  if (const auto* arr = root.find("entries"); arr && arr->is_array()) {
    for (const auto& item : arr->as_array()) {
      if (!item.is_object()) continue;
      Entry e;
      if (const auto v = item.get_string("link")) e.link = *v;
      if (const auto v = item.get_string("target")) e.target = *v;
      if (const auto v = item.get_string("software")) e.software = *v;

      const std::string kind = item.get_string("kind").value_or("symlink");
      if (kind == "wrapper") {
        // Legacy java -jar wrapper: migrate to Script with explicit argv.
        e.kind = LinkKind::Script;
        e.argv = {"java", "-jar", e.target};
      } else {
        e.kind = link_kind_from(kind);
        if (e.kind == LinkKind::Script) {
          if (const auto* argv = item.find("argv"); argv && argv->is_array()) {
            for (const auto& t : argv->as_array())
              if (t.is_string()) e.argv.push_back(t.as_string());
          }
        }
      }

      if (!e.link.empty() && !e.target.empty()) cfg.entries.push_back(std::move(e));
    }
  }
  return cfg;
}

om::json::Value to_json(const Config& cfg) {
  using om::json::Value;

  Value root(om::json::Object{});
  root.set("version", Value(cfg.version));
  root.set("opt_dir", Value(cfg.opt_dir));
  root.set("bin_dir", Value(cfg.bin_dir));

  Value arr(om::json::Array{});
  for (const auto& e : cfg.entries) {
    Value o(om::json::Object{});
    o.set("link", Value(e.link));
    o.set("target", Value(e.target));
    o.set("software", Value(e.software));
    o.set("kind", Value(std::string(to_string(e.kind))));
    if (e.kind == LinkKind::Script && !e.argv.empty()) {
      Value argv(om::json::Array{});
      for (const auto& t : e.argv) argv.push(Value(t));
      o.set("argv", std::move(argv));
    }
    arr.push(std::move(o));
  }
  root.set("entries", std::move(arr));
  return root;
}

}  // namespace

fs::path default_path() {
  fs::path base;
  if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
    base = xdg;
  } else if (const char* home = std::getenv("HOME"); home && *home) {
    base = fs::path(home) / ".config";
  } else {
    base = fs::current_path() / ".config";
  }
  return base / "opt-manager" / "config.json";
}

std::expected<Config, std::string> load(const fs::path& path) {
  std::error_code ec;
  if (!fs::exists(path, ec)) return Config{};  // defaults

  std::ifstream in(path);
  if (!in) return std::unexpected("无法读取配置: " + path.string());

  std::string content((std::istreambuf_iterator<char>(in)),
                      std::istreambuf_iterator<char>());

  auto parsed = om::json::parse(content);
  if (!parsed) return std::unexpected(parsed.error().what());
  if (!parsed->is_object()) return Config{};  // not an object: treat as empty

  return from_json(*parsed);
}

std::expected<void, std::string> save(const Config& cfg, const fs::path& path) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);

  std::ofstream out(path);
  if (!out) return std::unexpected("无法写入配置: " + path.string());

  out << om::json::dump(to_json(cfg)) << '\n';
  return {};
}

}  // namespace om::config

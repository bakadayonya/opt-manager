#include "package.hpp"

#include <string>
#include <system_error>

#include "fsutil.hpp"
#include "json.hpp"

namespace om::package {

namespace {

constexpr std::string_view kManifestName = "opt-manager.json";

// Parse a JSON array of strings, if present and an array.
std::vector<std::string> string_array(const om::json::Value* v) {
  std::vector<std::string> out;
  if (!v || !v->is_array()) return out;
  for (const auto& item : v->as_array()) {
    if (item.is_string()) out.push_back(item.as_string());
  }
  return out;
}

}  // namespace

std::optional<Manifest> load(const fs::path& dir) {
  const fs::path manifest = dir / kManifestName;
  std::error_code ec;
  if (!fs::exists(manifest, ec)) return std::nullopt;

  const std::string content = fsutil::read_file(manifest);
  if (content.empty()) return std::nullopt;

  const auto parsed = om::json::parse(content);
  if (!parsed || !parsed->is_object()) return std::nullopt;

  const std::vector<std::string> prefix = string_array(parsed->find("prefix"));

  Manifest out;
  out.exclude = string_array(parsed->find("exclude"));

  const auto* commands = parsed->find("commands");
  if (!commands || !commands->is_array()) return out;

  for (const auto& item : commands->as_array()) {
    if (!item.is_object()) continue;

    const auto name = item.get_string("name");
    const auto program = item.get_string("program");
    if (!name || !program || name->empty() || program->empty()) continue;

    Command cmd;
    cmd.name = *name;

    // Resolve program: absolute as-is; relative-with-slash against dir;
    // bare name stays bare (resolved via PATH).
    if (program->find('/') != std::string::npos) {
      fs::path prog(*program);
      if (prog.is_relative()) prog = dir / prog;
      cmd.program = prog.lexically_normal().string();
    } else {
      cmd.program = *program;
    }

    // argv = prefix ++ [program] ++ args
    std::vector<std::string> argv = prefix;
    argv.push_back(cmd.program);
    for (auto& a : string_array(item.find("args"))) argv.push_back(std::move(a));
    cmd.argv = std::move(argv);

    out.commands.push_back(std::move(cmd));
  }
  return out;
}

}  // namespace om::package

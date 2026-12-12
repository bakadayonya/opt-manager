// opt-manager — per-software package manifest parsing.
//
// A software directory under /opt may contain an `opt-manager.json` file that
// declares script wrappers to generate. Format:
//
//   {
//     "prefix": ["qemu-x86_64", "-L", "/opt/x86root"],   // optional
//     "commands": [
//       {
//         "name": "aapt2",                                // required: link name
//         "program": "/path/to/aapt2",                    // required: executable
//         "args": ["--fixed"]                             // optional: fixed args
//       }
//     ]
//   }
//
// Each command produces a wrapper script in bin_dir:
//   #!/bin/sh
//   exec <prefix...> <program> <args...> "$@"
//
// `program` may be absolute, relative to the software directory, or a bare
// command name (resolved via PATH). Relative paths resolve against the
// software directory.
#pragma once

#include <filesystem>
#include <vector>

#include "model.hpp"

namespace fs = std::filesystem;

namespace om::package {

// Parse `<dir>/opt-manager.json`. Returns std::nullopt when absent or invalid
// (caller may ignore or report). On success returns the declared commands with
// argv fully expanded (prefix ++ program ++ args).
[[nodiscard]] std::optional<std::vector<Command>> load(const fs::path& dir);

}  // namespace om::package

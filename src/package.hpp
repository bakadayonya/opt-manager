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
//     ],
//     "exclude": ["lld", "bcc_compat"]                    // optional: names to
//                                                         //   exclude from auto
//                                                         //   discovery
//   }
//
// Each command produces a wrapper script in bin_dir:
//   #!/bin/sh
//   exec <prefix...> <program> <args...> "$@"
//
// `program` may be absolute, relative to the software directory, or a bare
// command name (resolved via PATH). Relative paths resolve against the
// software directory.
//
// `exclude` lists names (executables or commands) that this package should NOT
// expose — e.g. binaries that fail to run under the host architecture, or
// names already provided by another package.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "model.hpp"

namespace fs = std::filesystem;

namespace om::package {

struct Manifest {
  std::vector<Command> commands;
  std::vector<std::string> exclude;
};

// Parse `<dir>/opt-manager.json`. Returns std::nullopt when absent or invalid
// (caller may ignore or report). On success returns the declared commands with
// argv fully expanded (prefix ++ program ++ args), plus the exclude list.
[[nodiscard]] std::optional<Manifest> load(const fs::path& dir);

}  // namespace om::package

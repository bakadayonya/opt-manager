// opt-manager — interactive REPL with line editing and history.
#pragma once

#include "line_edit.hpp"

namespace om {

class Manager;

namespace repl {

// Run the interactive loop. `editor` provides arrow-key editing and history.
void run(Manager& mgr, line_edit::Editor& editor);

}  // namespace repl
}  // namespace om

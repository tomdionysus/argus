//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The status line Claude Code shows under its prompt: a line of the session's context, then one
// of Argus's: whether the tree has an index, and the calls of this session and of today.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "argus/mcp/usage.h"

namespace argus::mcp {

// What Claude Code gives a status line command on stdin, of what is shown.
struct StatusContext {
  std::string directory;  // workspace.current_dir, else cwd
  std::string model;      // model.display_name
  std::optional<std::int64_t> context_percent;
};

// Nothing, with the reason in error, if the input is not JSON or names no directory.
std::optional<StatusContext> parse_status_context(std::string_view json, std::string& error);

// The branch a .git/HEAD names, or the first seven digits of a detached head; empty otherwise.
std::string branch_of(std::string_view head);

struct StatusFacts {
  StatusContext context;
  std::string project;  // the root's last component
  std::string branch;
  bool indexed = false;
  std::size_t files = 0;
  Usage usage;
};

// Two lines, the second without a newline after it.
std::string status_line(const StatusFacts& facts);

}  // namespace argus::mcp

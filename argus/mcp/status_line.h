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
#include <vector>

#include "argus/mcp/usage.h"
#include "argus/port/clock.h"
#include "argus/port/files.h"

namespace argus::mcp {

// What Claude Code gives a status line command on stdin, of what is shown.
struct StatusContext {
  std::string directory;  // workspace.current_dir, else cwd
  std::string model;      // model.display_name
  std::optional<std::int64_t> context_percent;
  std::string session;  // session_id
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

// The whole status line from what Claude Code gives on stdin. `cache` is ~/.cache/argus, empty
// without HOME; `ancestors` the process's, nearest first. Opens no index for writing and refreshes
// nothing. Given a session id it takes that session's status line lock without waiting, and gives
// way when another run holds it.
std::string run_status_line(port::Files& files, const port::Clock& clock, std::string_view input, const std::string& cache,
                            const std::vector<std::int64_t>& ancestors);

}  // namespace argus::mcp

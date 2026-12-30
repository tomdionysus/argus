//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The process port: runs another program (git, claude) and collects its output and, apart, the
// start of its error output. The program is found on PATH; nothing goes through a shell.
//
// Waits: run() waits for at most its deadline, then kills the child and reports timed_out.

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

namespace argus::port {

// The most of a child's stderr kept; the rest is read and dropped, so the child never blocks.
inline constexpr std::size_t kMaxErrorOutput = 4096;

struct ProcessResult {
  bool started = false;
  int status = -1;  // the exit status, or -1 if killed or not started
  bool timed_out = false;
  bool truncated = false;  // output passed max_output and the rest was discarded
  std::string out;
  std::string err;  // the first kMaxErrorOutput bytes of stderr
};

class Process {
 public:
  virtual ~Process() = default;
  virtual ProcessResult run(const std::vector<std::string>& argv, const std::string& directory, std::chrono::milliseconds deadline, std::size_t max_output) = 0;
  // Replaces this process with `argv` on the same stdio and process id, flushing stdout first.
  // Returns only if that could not be done, with the reason. Called from one thread, with no other
  // thread at work.
  virtual std::string replace(const std::vector<std::string>& argv) = 0;
};

}  // namespace argus::port

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The process port: runs another program (git) and collects its output. The program is found
// on PATH; nothing goes through a shell.
//
// Waits: run() waits for at most its deadline, then kills the child and reports timed_out.

#include <chrono>
#include <string>
#include <vector>

namespace argus::port {

struct ProcessResult {
  bool started = false;
  int status = -1;  // the exit status, or -1 if killed or not started
  bool timed_out = false;
  bool truncated = false;  // output passed max_output and the rest was discarded
  std::string out;
};

class Process {
 public:
  virtual ~Process() = default;
  virtual ProcessResult run(const std::vector<std::string>& argv, const std::string& directory, std::chrono::milliseconds deadline, std::size_t max_output) = 0;
};

}  // namespace argus::port

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Runs a program by posix_spawnp, reading its output through a pipe: the adapter of
// port::Process.

#include "argus/port/process.h"

namespace argus::system {

class SystemProcess final : public port::Process {
 public:
  port::ProcessResult run(const std::vector<std::string>& argv, const std::string& directory, std::chrono::milliseconds deadline,
                          std::size_t max_output) override;
  std::string replace(const std::vector<std::string>& argv) override;
};

}  // namespace argus::system

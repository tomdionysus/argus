//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The environment port: variables, the directory the process started in, and the processes it
// descends from.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace argus::port {

class Environment {
 public:
  virtual ~Environment() = default;
  virtual std::optional<std::string> variable(const std::string& name) const = 0;
  virtual std::string current_directory() const = 0;
  virtual std::int64_t process_id() const = 0;
  // This process's ancestors, its parent first, as far as they can be read and at most depth.
  virtual std::vector<std::int64_t> ancestors(std::size_t depth) const = 0;
  // The absolute path of this program's binary, links resolved; nothing if it cannot be read.
  virtual std::optional<std::string> executable() const = 0;
};

}  // namespace argus::port

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Where Argus keeps its state on this machine, from the environment: the index under
// $XDG_CACHE_HOME/argus (or ~/.cache/argus) and the configuration at
// $XDG_CONFIG_HOME/argus/config.yaml (or ~/.config/argus/config.yaml).

#include <optional>
#include <string>

#include "argus/port/environment.h"

namespace argus::index {

struct Locations {
  std::string cache;   // the directory that holds one store directory per root
  std::string config;  // the configuration file, which need not exist
};

// Nothing when neither the XDG variable nor HOME is set to an absolute path.
std::optional<Locations> locate(const port::Environment& environment);

}  // namespace argus::index

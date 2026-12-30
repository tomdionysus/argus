//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/locations.h"

namespace argus::index {

namespace {

std::optional<std::string> base(const port::Environment& environment, const char* xdg, const char* fallback) {
  const auto set = environment.variable(xdg);
  if (set && !set->empty() && set->front() == '/') return *set;
  const auto home = environment.variable("HOME");
  if (home && !home->empty() && home->front() == '/') return *home + fallback;
  return std::nullopt;
}

}  // namespace

std::optional<Locations> locate(const port::Environment& environment) {
  const auto cache = base(environment, "XDG_CACHE_HOME", "/.cache");
  const auto config = base(environment, "XDG_CONFIG_HOME", "/.config");
  if (!cache || !config) return std::nullopt;
  return Locations{*cache + "/argus", *config + "/argus/config.yaml"};
}

}  // namespace argus::index

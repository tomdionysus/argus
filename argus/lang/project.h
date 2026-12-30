//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The top tier: what a project's LLMS.yaml says of the project and its components. The file is
// untrusted data, read with yaml-cpp; only the fields map shows are taken.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace argus::lang {

struct Component {
  std::string name;
  std::string path;    // relative to the root, without ./ before or / after; empty for the root
  bool inside = true;  // false when the path climbs out with .. or starts at /
  std::string description;
};

struct Project {
  std::string name;
  std::string kind;
  std::string status;
  std::string version;
  std::string description;
  std::vector<Component> components;
};

inline constexpr std::size_t max_project_bytes = 1 << 20;
inline constexpr std::size_t max_components = 256;

// The project an LLMS.yaml describes, or nothing with why: over max_project_bytes, not YAML, or
// not a mapping. A field that is not a string is left out; whitespace runs become one space.
std::optional<Project> read_project(std::string_view bytes, std::string& error);

}  // namespace argus::lang

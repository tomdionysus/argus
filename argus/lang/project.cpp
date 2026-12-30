//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/lang/project.h"

#include <yaml-cpp/yaml.h>

#include <exception>

namespace argus::lang {

namespace {

// A field's text with its whitespace runs made one space, or empty when it is not a string.
std::string text_of(const YAML::Node& node) {
  if (!node || !node.IsScalar()) return {};
  std::string out;
  bool space = false;
  for (const char c : node.Scalar()) {
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      space = !out.empty();
      continue;
    }
    if (space) out += ' ';
    space = false;
    out += c;
  }
  return out;
}

// A field of a mapping, or a null node when the node is not a mapping.
YAML::Node field(const YAML::Node& node, const char* name) { return node && node.IsMap() ? node[name] : YAML::Node(); }

Component component_of(const YAML::Node& node) {
  Component c;
  c.name = text_of(field(node, "name"));
  c.description = text_of(field(node, "description"));
  std::string path = text_of(field(node, "path"));
  c.inside = !path.empty() && path[0] != '/';
  while (path.compare(0, 2, "./") == 0) path.erase(0, 2);
  while (!path.empty() && path.back() == '/') path.pop_back();
  if (path == ".") path.clear();
  for (std::size_t at = 0; at <= path.size();) {
    const std::size_t end = std::min(path.find('/', at), path.size());
    if (path.compare(at, end - at, "..") == 0 && end - at == 2) c.inside = false;
    at = end + 1;
  }
  c.path = std::move(path);
  return c;
}

}  // namespace

std::optional<Project> read_project(std::string_view bytes, std::string& error) {
  if (bytes.size() > max_project_bytes) {
    error = "over 1 MiB";
    return std::nullopt;
  }
  YAML::Node top;
  try {
    top = YAML::Load(std::string(bytes));
  } catch (const YAML::Exception& e) {
    error = "line " + std::to_string(e.mark.line + 1) + ": " + e.msg;
    return std::nullopt;
  } catch (const std::exception& e) {
    error = e.what();
    return std::nullopt;
  }
  if (!top.IsMap()) {
    error = "not a mapping";
    return std::nullopt;
  }
  Project p;
  try {
    const YAML::Node project = top["project"];
    p.name = text_of(field(project, "name"));
    p.kind = text_of(field(project, "kind"));
    p.status = text_of(field(project, "status"));
    p.version = text_of(field(project, "version"));
    p.description = text_of(field(project, "description"));
    const YAML::Node components = top["components"];
    if (components && components.IsSequence()) {
      for (const YAML::Node& node : components) {
        if (p.components.size() == max_components) break;
        if (node.IsMap()) p.components.push_back(component_of(node));
      }
    }
  } catch (const std::exception& e) {
    error = e.what();
    return std::nullopt;
  }
  return p;
}

}  // namespace argus::lang

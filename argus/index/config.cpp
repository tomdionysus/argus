//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/config.h"

#include <yaml-cpp/yaml.h>

namespace argus::index {

namespace {

std::vector<std::string> string_list(const YAML::Node& node, const std::string& where) {
  if (!node.IsSequence()) throw std::runtime_error(where + " is not a list");
  std::vector<std::string> out;
  for (const auto& item : node) {
    if (!item.IsScalar()) throw std::runtime_error(where + " holds something that is not a path");
    out.push_back(item.as<std::string>());
  }
  return out;
}

}  // namespace

std::vector<std::string> Config::exclusions_for(const std::string& root) const {
  std::vector<std::string> out = exclude;
  const auto it = root_exclude.find(root);
  if (it != root_exclude.end()) out.insert(out.end(), it->second.begin(), it->second.end());
  return out;
}

std::optional<Config> parse_config(std::string_view text, std::string& error) {
  Config config;
  try {
    const YAML::Node doc = YAML::Load(std::string(text));
    if (!doc || doc.IsNull()) return config;
    if (!doc.IsMap()) throw std::runtime_error("the file is not a map of keys");
    for (const auto& entry : doc) {
      const std::string key = entry.first.as<std::string>();
      if (key == "exclude") {
        config.exclude = string_list(entry.second, "exclude");
      } else if (key == "max_files") {
        const auto value = entry.second.as<long long>();
        if (value <= 0) throw std::runtime_error("max_files must be positive");
        config.max_files = static_cast<std::size_t>(value);
      } else if (key == "roots") {
        if (!entry.second.IsMap()) throw std::runtime_error("roots is not a map of root paths");
        for (const auto& root : entry.second) {
          const std::string path = root.first.as<std::string>();
          if (!root.second.IsMap()) throw std::runtime_error("roots: " + path + " is not a map");
          for (const auto& setting : root.second) {
            const std::string name = setting.first.as<std::string>();
            if (name != "exclude") throw std::runtime_error("roots: " + path + ": unknown key " + name);
            config.root_exclude[path] = string_list(setting.second, "roots: " + path + ": exclude");
          }
        }
      } else {
        throw std::runtime_error("unknown key " + key);
      }
    }
  } catch (const std::exception& e) {
    error = std::string("config: ") + e.what();
    return std::nullopt;
  }
  return config;
}

}  // namespace argus::index

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The user's configuration, ~/.config/argus/config.yaml. Every key is optional:
//
//   exclude: [vendor]              # excluded under every root
//   max_files: 200000              # the bound on a root's file set
//   roots:
//     /Users/me/src/big:
//       exclude: [third_party, build/fetch]
//   allow: [/Users/me/src]         # where a call's `root` may lie, beyond the session's own
//   trees:                         # names a call's `root` may give for a tree
//     big: /Users/me/src/big
//
// An exclusion is a path relative to the root, matched by whole components. A key the reader does
// not know is an error, so that a misspelt one is not silently ignored.

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace argus::index {

struct Config {
  std::vector<std::string> exclude;
  std::optional<std::size_t> max_files;
  std::map<std::string, std::vector<std::string>> root_exclude;
  std::vector<std::string> allow;            // absolute prefixes
  std::map<std::string, std::string> trees;  // name to absolute path

  // Every exclusion that applies under `root`.
  std::vector<std::string> exclusions_for(const std::string& root) const;
};

// Nothing on failure, with the reason in error. Empty text is an empty configuration.
std::optional<Config> parse_config(std::string_view text, std::string& error);

}  // namespace argus::index

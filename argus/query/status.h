//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The answer to `argus status`: what the index of a root holds, what was left out and why,
// and what the refresh that preceded it did.

#include <string>

#include "argus/index/indexer.h"
#include "argus/store/store.h"

namespace argus::query {

struct StatusInput {
  std::string root;
  std::string store_directory;
  const store::Snapshot* snapshot = nullptr;
  const index::IndexReport* refresh = nullptr;
  std::size_t listed = 10;  // at most this many paths of each left-out kind
};

std::string status(const StatusInput& input);

}  // namespace argus::query

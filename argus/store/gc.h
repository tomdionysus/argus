//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Removing the stores nothing will use again, in every format's directory and in the flat layout
// 0.1.0 wrote, so an old format's stores age out once no old server uses them. A store goes when its root is gone, when it names no
// root (a writer died before its first manifest), when its root's hash leads to another directory,
// or when its `used` stamp is older than the request allows; a store with no stamp that reads is
// stamped now and starts ageing. Given paths, only the stores of the roots they lead to go, whatever their state. Each is
// judged and removed under its own lock, so a writer at work keeps its store; a directory not
// named as a store is never touched.
//
// Thread safety: none; one caller at a time. Waits: at most `deadline` for each store's lock.

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "argus/port/files.h"

namespace argus::store {

struct Collected {
  std::string directory;
  std::string root;  // as its root file named it; empty when it named none
  std::string reason;
  std::uint64_t bytes = 0;
};

struct GcRequest {
  std::int64_t now = 0;            // wall seconds
  std::int64_t unused_for = 0;     // seconds since its last use after which a store goes
  std::vector<std::string> roots;  // when given, the stores of these roots go, and nothing else
};

struct GcReport {
  std::vector<Collected> removed;  // in directory order
  std::size_t kept = 0;
  std::vector<std::string> busy;     // stores whose lock another process held past the deadline
  std::vector<std::string> unknown;  // roots asked for that have no store
  std::vector<std::string> formats;  // older formats' directories removed once empty
};

GcReport collect_garbage(port::Files& files, const std::string& cache, const GcRequest& request, std::chrono::milliseconds deadline);

}  // namespace argus::store

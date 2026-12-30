//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The watcher port: tells Argus which paths under a root changed. Events may be coalesced,
// repeated or name a directory; the receiver treats them as hints and checks the files.
//
// Thread safety: the callback runs on the watcher's own thread, never inside watch().

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace argus::port {

class Watcher {
 public:
  using Callback = std::function<void(const std::vector<std::string>& paths)>;
  virtual ~Watcher() = default;
  // Starts watching the tree under root. Returns 0 if the platform cannot watch it, in which
  // case the caller checks files itself.
  virtual std::uint64_t watch(const std::string& root, Callback on_change) = 0;
  // Stops one watch; when this returns its callback will not run again.
  virtual void unwatch(std::uint64_t id) = 0;
};

}  // namespace argus::port

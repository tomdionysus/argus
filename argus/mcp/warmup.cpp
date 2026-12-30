//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/warmup.h"

#include <exception>

namespace argus::mcp {

void Warmup::begin() {
  core::Lock lock(_mutex);
  _running = true;
}

void Warmup::run(const Refresh& startup) {
  // Nothing may escape the startup thread: a failure here is met again by the first call.
  try {
    std::string error;
    if (!startup(error)) _log.warning("the refresh at start failed: " + error);
  } catch (const std::exception& e) {
    _log.error(std::string("the refresh at start failed: ") + e.what());
  } catch (...) {
    _log.error("the refresh at start failed");
  }
  core::Lock lock(_mutex);
  _running = false;
  _done.notify_all();
}

bool Warmup::running() {
  core::Lock lock(_mutex);
  return _running;
}

std::optional<Indexed> Warmup::refresh(std::string& error) {
  {
    core::Lock lock(_mutex);
    _done.wait(_mutex, [&]() ARGUS_REQUIRES(_mutex) { return !_running; });
  }
  return _refresh(error);
}

}  // namespace argus::mcp

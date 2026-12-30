//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The refresh a server makes as it starts, off the serving thread, so that the handshake is
// answered at once and the index is there before the first call. A call that arrives meanwhile
// waits for it, then refreshes as any call does: one refresh runs at a time.
//
// Thread safety: begin() and refresh() on the serving thread, run() on the startup thread, which
// the caller starts after begin() and joins. Waits: refresh() waits for a running startup refresh,
// as long as it takes, which is no longer than the call would have taken to refresh itself.

#include <string>

#include "argus/core/thread_safety.h"
#include "argus/mcp/tools.h"
#include "argus/port/log.h"

namespace argus::mcp {

class Warmup {
 public:
  Warmup(Refresh refresh, port::Logger log) : _refresh(std::move(refresh)), _log(std::move(log)) {}

  // Marks the startup refresh as begun, before its thread exists.
  void begin();
  // The startup refresh, given apart from a call's so that the two share no state; its answer is
  // dropped, and a failure is logged.
  void run(const Refresh& startup);
  // Whether the startup refresh has begun and not yet finished.
  bool running();
  // A call's refresh.
  std::optional<Indexed> refresh(std::string& error);

 private:
  Refresh _refresh;
  port::Logger _log;
  core::Mutex _mutex;
  core::Condition _done;
  bool _running ARGUS_GUARDED_BY(_mutex) = false;
};

}  // namespace argus::mcp

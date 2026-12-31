//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "argus/core/thread_safety.h"
#include "argus/port/executor.h"
#include "argus/port/files.h"
#include "argus/port/log.h"
#include "argus/port/process.h"

namespace argus::mcp {

inline constexpr std::chrono::milliseconds kUpgradeCheckDeadline{2000};
inline constexpr std::chrono::milliseconds kUpgradeIndexDeadline{60000};

// Moves a running server to a new binary installed over its own (the design: "A running server
// upgrades itself"). after_answer is called from the serving thread alone; the check runs on
// `background`, which must outlive every task posted to it: its owner stops it before this goes.
class Upgrade {
 public:
  // `executable` is the server's own binary, read at start (empty: never upgrade); `version` the
  // one it runs; `root` the session's tree, where the new binary indexes before it takes over.
  Upgrade(port::Files& files, port::Process& process, port::Executor& background, port::Logger log, std::string executable, std::string version,
          std::string root);

  // After each answer has been written in full. Starts a check when the binary has changed; once a
  // check has passed and the moment is `quiet` (no input read and waiting, the startup refresh
  // done), replaces this process with the new binary, resumed from `state`. Returns at once
  // otherwise; it waits on no child itself.
  void after_answer(bool quiet, const std::string& state);

  // A line to put before an answer while a newer binary is installed and has not yet taken over,
  // naming this version and the new one once its check has passed; empty otherwise. Called on
  // the serving thread; it reads the binary's identity, and waits on nothing else.
  std::string stale_note() const;

 private:
  struct Identity {
    bool exists = false;
    std::uint64_t inode = 0;
    std::uint64_t size = 0;
    std::int64_t mtime_ns = 0;
    bool operator==(const Identity&) const = default;
  };
  enum class Phase { idle, checking, ready };

  Identity identity() const;
  void check();  // on the background thread

  port::Files& _files;
  port::Process& _process;
  port::Executor& _background;
  port::Logger _log;
  std::string _executable;
  std::string _version;
  std::string _root;
  Identity _known;  // the serving thread's: the file as last acted on (at start, checked or refused)
  mutable core::Mutex _mutex;
  Phase _phase ARGUS_GUARDED_BY(_mutex) = Phase::idle;
  std::string _ready ARGUS_GUARDED_BY(_mutex);  // the version that passed its check
};

}  // namespace argus::mcp

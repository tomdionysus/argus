//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The calls each MCP session makes, recorded beside the index so that a status line can show
// them. Claude Code tells neither the server nor the status line which session it serves, but
// both are its children: a server's record names the server's parent, and a status line finds
// the record whose parent is the nearest of its own ancestors.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "argus/port/clock.h"
#include "argus/port/files.h"

namespace argus::mcp {

// The directory under a store's directory that holds the records, one file per server.
inline constexpr std::string_view sessions_directory = "sessions";

struct SessionRecord {
  std::int64_t parent = 0;   // the process that started the server: the session
  std::int64_t started = 0;  // wall seconds
  std::int64_t day = 0;      // the local day that today counts in
  std::uint64_t today = 0;
  std::uint64_t total = 0;
  bool ended = false;  // the client closed the stream
};

std::optional<SessionRecord> parse_session(std::string_view bytes);
std::string format_session(const SessionRecord& record);

// Days since 1970-01-01 in the zone whose offset from UTC is given.
std::int64_t local_day(std::int64_t wall_seconds, std::int64_t utc_offset_seconds);

// One server's record, at <store>/sessions/<self>. The constructor writes it with no calls, so
// that one a reused process id left is replaced, and removes the records of earlier days. A
// record that cannot be written is not an error: the count is a convenience, never a reason for a
// call to fail.
class SessionLog {
 public:
  // `resumed`: this process replaced the session's server, and keeps that server's record of this
  // session when there is one.
  SessionLog(port::Files& files, const port::Clock& clock, std::string store_directory, std::int64_t self, std::int64_t parent, bool resumed = false);
  void count();  // one call answered
  void end();    // the session is over
  const SessionRecord& record() const { return _record; }

 private:
  void write();

  port::Files& _files;
  const port::Clock& _clock;
  std::string _directory;
  std::string _path;
  SessionRecord _record;
};

struct Usage {
  bool serving = false;       // a live record of this session was found
  std::uint64_t session = 0;  // its calls
  std::uint64_t today = 0;    // every session's calls on this tree today
};

// The usage seen from a process whose ancestors are given, nearest first. The nearest ancestor
// that is a live record's parent is the session; between two such records the later started
// wins.
Usage read_usage(port::Files& files, const std::string& store_directory, const std::vector<std::int64_t>& ancestors, std::int64_t day);

}  // namespace argus::mcp

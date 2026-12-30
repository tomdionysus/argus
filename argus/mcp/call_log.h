//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Every call, MCP's and the command line's, as one line in a log kept beside the indexes: who asked,
// what, how long the answer took, how large it was and what it was marked. Never the answer
// itself. One file a local day, each capped, the last seven days kept; lines are appended in one
// write each, so processes share the log without a lock.

#include <cstdint>
#include <string>
#include <string_view>

#include "argus/mcp/json.h"
#include "argus/port/clock.h"
#include "argus/port/files.h"

namespace argus::mcp {

// The directory under the cache that holds the log.
inline constexpr std::string_view calls_directory = "calls";
inline constexpr std::string_view calls_header = "argus-calls 1";
inline constexpr std::size_t max_call_argument = 200;      // bytes of one argument string
inline constexpr std::size_t max_call_line = 2048;         // bytes of one line, its newline included
inline constexpr std::uint64_t max_calls_file = 8u << 20;  // bytes of one day's file
inline constexpr std::int64_t calls_kept_days = 7;

// What an answer was, beyond its text.
enum CallMark : unsigned {
  mark_empty = 1,      // nothing was found
  mark_fallback = 2,   // a miss answered from a wider reading
  mark_name_only = 4,  // calls counted by name only
  mark_stale = 8,      // the refresh failed; answered from the index as it stood
};

struct CallEntry {
  std::int64_t wall = 0;  // seconds
  std::string session;    // the client's session id, or empty when none was given
  std::string via;        // mcp or cli
  std::string root;
  std::string tool;
  std::int64_t ms = 0;
  std::uint64_t bytes = 0;
  int exit = 0;  // 0 answered, 1 could not be answered, 2 refused
  unsigned marks = 0;
  Json arguments;  // the MCP arguments, or the verb's words as an array
};

// The day's date, YYYY-MM-DD, from days since 1970-01-01.
std::string civil_date(std::int64_t day);

// One line, with its newline: the fields in order, tab-separated, a tab or newline within the
// session, root or tool written as `?`, each argument string cut at max_call_argument and the
// line at max_call_line.
std::string format_call(const CallEntry& entry);

// A line's session and root, or false if it is not a call line.
bool parse_call(std::string_view line, std::string_view& session, std::string_view& root);

// The log in `directory` (~/.cache/argus/calls). Recording never throws: a call not logged costs
// the figures, not the call. Called from one thread.
class CallLog {
 public:
  CallLog(port::Files& files, const port::Clock& clock, std::string directory) : _files(files), _clock(clock), _directory(std::move(directory)) {}
  void record(const CallEntry& entry);

 private:
  port::Files& _files;
  const port::Clock& _clock;
  std::string _directory;
};

struct CallCounts {
  std::uint64_t session = 0;  // the day's calls with this session id
  std::uint64_t today = 0;    // the day's calls answered from this root or a tree under it
};

// Counts the day's calls in the log in `directory`. Nothing when it cannot be read.
CallCounts count_calls(port::Files& files, const std::string& directory, std::string_view session, std::string_view root, std::int64_t day);

}  // namespace argus::mcp

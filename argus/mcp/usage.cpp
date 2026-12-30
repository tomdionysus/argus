//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/usage.h"

#include <charconv>
#include <exception>

namespace argus::mcp {
namespace {

constexpr std::string_view kHeader = "argus-session 1";
constexpr std::size_t kMaxRecord = 4096;

template <typename T>
bool whole(std::string_view text, T& out) {
  if (text.empty()) return false;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
  return error == std::errc() && end == text.data() + text.size();
}

std::string sessions_of(const std::string& store_directory) { return store_directory + "/" + std::string(sessions_directory); }

}  // namespace

std::optional<SessionRecord> parse_session(std::string_view bytes) {
  if (bytes.size() > kMaxRecord) return std::nullopt;
  SessionRecord record;
  int seen = 0;  // a bit for each field
  bool first = true;
  while (!bytes.empty()) {
    const std::size_t end = std::min(bytes.find('\n'), bytes.size());
    const std::string_view line = bytes.substr(0, end);
    bytes.remove_prefix(std::min(end + 1, bytes.size()));
    if (first) {
      if (line != kHeader) return std::nullopt;
      first = false;
      continue;
    }
    const std::size_t space = line.find(' ');
    if (space == std::string_view::npos) return std::nullopt;
    const std::string_view key = line.substr(0, space);
    const std::string_view value = line.substr(space + 1);
    bool ok = false;
    int bit = 0;
    if (key == "parent") {
      ok = whole(value, record.parent);
      bit = 1;
    } else if (key == "started") {
      ok = whole(value, record.started);
      bit = 2;
    } else if (key == "day") {
      ok = whole(value, record.day);
      bit = 4;
    } else if (key == "today") {
      ok = whole(value, record.today);
      bit = 8;
    } else if (key == "total") {
      ok = whole(value, record.total);
      bit = 16;
    } else if (key == "ended") {
      ok = value == "0" || value == "1";
      bit = 32;
      record.ended = value == "1";
    }
    if (!ok || (seen & bit) != 0) return std::nullopt;
    seen |= bit;
  }
  if (seen != 63) return std::nullopt;
  return record;
}

std::string format_session(const SessionRecord& record) {
  return std::string(kHeader) + "\nparent " + std::to_string(record.parent) + "\nstarted " + std::to_string(record.started) + "\nday " +
         std::to_string(record.day) + "\ntoday " + std::to_string(record.today) + "\ntotal " + std::to_string(record.total) + "\nended " +
         (record.ended ? "1" : "0") + "\n";
}

std::int64_t local_day(std::int64_t wall_seconds, std::int64_t utc_offset_seconds) {
  const std::int64_t local = wall_seconds + utc_offset_seconds;
  return local >= 0 ? local / 86'400 : -((-local + 86'399) / 86'400);
}

SessionLog::SessionLog(port::Files& files, const port::Clock& clock, std::string store_directory, std::int64_t self, std::int64_t parent, bool resumed)
    : _files(files), _clock(clock), _directory(sessions_of(store_directory)), _path(_directory + "/" + std::to_string(self)) {
  const std::int64_t now = _clock.wall_seconds();
  _record.parent = parent;
  _record.started = now;
  _record.day = local_day(now, _clock.utc_offset(now));
  try {
    _files.make_directories(_directory);
    const std::string mine = std::to_string(self);
    if (resumed) {
      const auto kept = parse_session(_files.read(_path, kMaxRecord + 1).value_or(""));
      if (kept && kept->parent == parent && !kept->ended) _record = *kept;
    }
    for (const auto& entry : _files.list(_directory)) {
      if (!entry.regular || entry.name == mine) continue;
      const std::string path = _directory + "/" + entry.name;
      const auto other = parse_session(_files.read(path, kMaxRecord + 1).value_or(""));
      if (!other || other->day != _record.day) _files.remove(path);
    }
  } catch (const std::exception&) {
    // A record not kept costs the status line its count, nothing more.
  }
  write();
}

void SessionLog::count() {
  const std::int64_t now = _clock.wall_seconds();
  const std::int64_t day = local_day(now, _clock.utc_offset(now));
  if (day != _record.day) {
    _record.day = day;
    _record.today = 0;
  }
  ++_record.today;
  ++_record.total;
  write();
}

void SessionLog::end() {
  _record.ended = true;
  write();
}

void SessionLog::write() {
  try {
    _files.write_atomic(_path, format_session(_record));
  } catch (const std::exception&) {
    // As above: the count is a convenience.
  }
}

Usage read_usage(port::Files& files, const std::string& store_directory, const std::vector<std::int64_t>& ancestors, std::int64_t day) {
  Usage usage;
  const std::string directory = sessions_of(store_directory);
  std::size_t nearest = ancestors.size();
  std::int64_t started = 0;
  try {
    for (const auto& entry : files.list(directory)) {
      if (!entry.regular) continue;
      const auto record = parse_session(files.read(directory + "/" + entry.name, kMaxRecord + 1).value_or(""));
      if (!record) continue;
      if (record->day == day) usage.today += record->today;
      if (record->ended) continue;
      for (std::size_t i = 0; i < ancestors.size() && i <= nearest; ++i) {
        if (ancestors[i] != record->parent) continue;
        if (i < nearest || record->started > started) {
          nearest = i;
          started = record->started;
          usage.serving = true;
          usage.session = record->total;
        }
        break;
      }
    }
  } catch (const std::exception&) {
    return {};
  }
  return usage;
}

}  // namespace argus::mcp

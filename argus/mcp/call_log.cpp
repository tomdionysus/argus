//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/call_log.h"

#include <array>
#include <cstdio>
#include <exception>
#include <optional>

#include "argus/mcp/usage.h"

namespace argus::mcp {
namespace {

// The length of `text` cut to at most `limit` bytes, never inside a UTF-8 character.
std::size_t cut_at(std::string_view text, std::size_t limit) {
  if (text.size() <= limit) return text.size();
  std::size_t end = limit;
  while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
  return end;
}

Json cut_strings(const Json& value) {
  switch (value.type()) {
    case Json::Type::string:
      return Json::string(value.text().substr(0, cut_at(value.text(), max_call_argument)));
    case Json::Type::array: {
      std::vector<Json> items;
      for (const auto& item : value.items()) items.push_back(cut_strings(item));
      return Json::array(std::move(items));
    }
    case Json::Type::object: {
      std::vector<std::pair<std::string, Json>> members;
      for (const auto& [name, member] : value.members()) members.emplace_back(name.substr(0, cut_at(name, max_call_argument)), cut_strings(member));
      return Json::object(std::move(members));
    }
    default:
      return value;
  }
}

std::string field(std::string_view text) {
  if (text.empty()) return "-";
  std::string out(text);
  for (char& c : out) {
    if (c == '\t' || c == '\n' || c == '\r') c = '?';
  }
  return out;
}

// Days since 1970-01-01 of a civil date, or nothing if `name` is not YYYY-MM-DD.tsv.
std::optional<std::int64_t> day_of_file(std::string_view name) {
  if (name.size() != 14 || name.substr(10) != ".tsv" || name[4] != '-' || name[7] != '-') return std::nullopt;
  auto number = [&](std::size_t at, std::size_t width) -> std::optional<std::int64_t> {
    std::int64_t n = 0;
    for (std::size_t i = at; i < at + width; ++i) {
      if (name[i] < '0' || name[i] > '9') return std::nullopt;
      n = n * 10 + (name[i] - '0');
    }
    return n;
  };
  const auto y = number(0, 4);
  const auto m = number(5, 2);
  const auto d = number(8, 2);
  if (!y || !m || !d || *m < 1 || *m > 12 || *d < 1 || *d > 31) return std::nullopt;
  // Days from civil, after Howard Hinnant.
  const std::int64_t year = *y - (*m <= 2 ? 1 : 0);
  const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
  const std::int64_t yoe = year - era * 400;
  const std::int64_t doy = (153 * (*m + (*m > 2 ? -3 : 9)) + 2) / 5 + *d - 1;
  const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146'097 + doe - 719'468;
}

std::string file_of(const std::string& directory, std::int64_t day) { return directory + "/" + civil_date(day) + ".tsv"; }

}  // namespace

std::string civil_date(std::int64_t day) {
  // Civil from days, after Howard Hinnant.
  const std::int64_t z = day + 719'468;
  const std::int64_t era = (z >= 0 ? z : z - 146'096) / 146'097;
  const std::int64_t doe = z - era * 146'097;
  const std::int64_t yoe = (doe - doe / 1460 + doe / 36'524 - doe / 146'096) / 365;
  const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const std::int64_t mp = (5 * doy + 2) / 153;
  const std::int64_t d = doy - (153 * mp + 2) / 5 + 1;
  const std::int64_t m = mp < 10 ? mp + 3 : mp - 9;
  const std::int64_t y = yoe + era * 400 + (m <= 2 ? 1 : 0);
  std::array<char, 16> out{};
  std::snprintf(out.data(), out.size(), "%04lld-%02lld-%02lld", static_cast<long long>(y), static_cast<long long>(m), static_cast<long long>(d));
  return out.data();
}

std::string format_call(const CallEntry& entry) {
  std::string marks;
  static constexpr std::array<std::pair<unsigned, std::string_view>, 4> names{
      {{mark_empty, "empty"}, {mark_fallback, "fallback"}, {mark_name_only, "name-only"}, {mark_stale, "stale"}}};
  for (const auto& [bit, name] : names) {
    if ((entry.marks & bit) == 0) continue;
    if (!marks.empty()) marks += ',';
    marks += name;
  }
  std::string line = std::to_string(entry.wall) + '\t' + field(entry.session) + '\t' + field(entry.via) + '\t' + field(entry.root) + '\t' + field(entry.tool) +
                     '\t' + std::to_string(entry.ms) + '\t' + std::to_string(entry.bytes) + '\t' + std::to_string(entry.exit) + '\t' + field(marks) + '\t';
  line += entry.arguments.is_null() ? std::string("-") : write_json(cut_strings(entry.arguments));
  line.resize(cut_at(line, max_call_line - 1));
  line += '\n';
  return line;
}

bool parse_call(std::string_view line, std::string_view& session, std::string_view& root) {
  std::array<std::string_view, 10> fields;
  std::size_t at = 0;
  for (std::size_t i = 0; i < fields.size(); ++i) {
    const std::size_t tab = i + 1 < fields.size() ? line.find('\t', at) : line.size();
    if (tab == std::string_view::npos) return false;
    fields[i] = line.substr(at, tab - at);
    at = tab + 1;
  }
  if (fields[0].empty()) return false;
  for (const char c : fields[0]) {
    if (c < '0' || c > '9') return false;
  }
  session = fields[1];
  root = fields[3];
  return true;
}

void CallLog::record(const CallEntry& entry) {
  try {
    const std::int64_t now = _clock.wall_seconds();
    const std::int64_t day = local_day(now, _clock.utc_offset(now));
    const std::string path = file_of(_directory, day);
    const std::string line = format_call(entry);
    const auto info = _files.stat(path);
    if (info.exists) {
      if (info.size >= max_calls_file) return;
      _files.append(path, line);
      return;
    }
    // The day's first call: make the place, drop what is more than a week old, start the file.
    _files.make_directories(_directory);
    for (const auto& item : _files.list(_directory)) {
      const auto old = day_of_file(item.name);
      if (item.regular && old && day - *old > calls_kept_days) _files.remove(_directory + "/" + item.name);
    }
    _files.append(path, std::string(calls_header) + "\n" + line);
  } catch (const std::exception&) {
    // A call not logged costs its figures, never the call.
  }
}

CallCounts count_calls(port::Files& files, const std::string& directory, std::string_view session, std::string_view root, std::int64_t day) {
  CallCounts counts;
  std::optional<std::string> bytes;
  try {
    bytes = files.read(file_of(directory, day), max_calls_file + max_call_line + calls_header.size() + 1);
  } catch (const std::exception&) {
    return counts;
  }
  if (!bytes) return counts;
  std::string_view rest(*bytes);
  while (!rest.empty()) {
    const std::size_t end = rest.find('\n');
    const std::string_view line = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
    std::string_view line_session;
    std::string_view line_root;
    if (!parse_call(line, line_session, line_root)) continue;
    if (!session.empty() && line_session == session) ++counts.session;
    if (line_root == root || (line_root.size() > root.size() && line_root.substr(0, root.size()) == root && line_root[root.size()] == '/')) ++counts.today;
  }
  return counts;
}

}  // namespace argus::mcp

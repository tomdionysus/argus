//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/status_line.h"

#include <chrono>
#include <exception>
#include <memory>
#include <vector>

#include "argus/index/file_set.h"
#include "argus/mcp/call_log.h"
#include "argus/mcp/json.h"
#include "argus/store/store.h"

namespace argus::mcp {
namespace {

constexpr std::string_view kDot = " \xC2\xB7 ";  // a middle dot between spaces

const Json* member(const Json& object, std::string_view a, std::string_view b) {
  const Json* outer = object.find(a);
  return outer != nullptr && outer->is_object() ? outer->find(b) : nullptr;
}

// A number as written, rounded to the nearest whole one; nothing if it is not a plain decimal.
std::optional<std::int64_t> rounded(const Json& value) {
  if (value.type() != Json::Type::number) return std::nullopt;
  const std::string& text = value.text();
  std::int64_t whole = 0;
  std::size_t i = 0;
  for (; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i) {
    if (whole > 1'000'000'000) return std::nullopt;
    whole = whole * 10 + (text[i] - '0');
  }
  if (i == 0) return std::nullopt;
  if (i + 1 < text.size() && text[i] == '.' && text[i + 1] >= '5' && text[i + 1] <= '9') ++whole;
  return whole;
}

std::string thousands(std::uint64_t n) {
  std::string digits = std::to_string(n);
  for (std::size_t at = digits.size(); at > 3; at -= 3) digits.insert(at - 3, ",");
  return digits;
}

std::string counted(std::uint64_t n, std::string_view one, std::string_view many) { return thousands(n) + " " + std::string(n == 1 ? one : many); }

std::string joined(const std::vector<std::string>& parts) {
  std::string out;
  for (const auto& part : parts) {
    if (part.empty()) continue;
    if (!out.empty()) out += kDot;
    out += part;
  }
  return out;
}

}  // namespace

std::optional<StatusContext> parse_status_context(std::string_view json, std::string& error) {
  const auto value = parse_json(json, error);
  if (!value) return std::nullopt;
  if (!value->is_object()) {
    error = "the status line's input is not an object";
    return std::nullopt;
  }
  StatusContext context;
  // The project the session's server was started in, before the shell's directory of the moment.
  const Json* directory = member(*value, "workspace", "project_dir");
  if (directory == nullptr || !directory->is_string() || directory->text().empty()) directory = member(*value, "workspace", "current_dir");
  if (directory == nullptr || !directory->is_string() || directory->text().empty()) directory = value->find("cwd");
  if (directory == nullptr || !directory->is_string() || directory->text().empty()) {
    error = "the status line's input names no directory";
    return std::nullopt;
  }
  context.directory = directory->text();
  if (const Json* model = member(*value, "model", "display_name"); model != nullptr && model->is_string()) context.model = model->text();
  if (const Json* used = member(*value, "context_window", "used_percentage"); used != nullptr) context.context_percent = rounded(*used);
  if (const Json* session = value->find("session_id"); session != nullptr && session->is_string()) context.session = session->text();
  return context;
}

std::string branch_of(std::string_view head) {
  while (!head.empty() && (head.back() == '\n' || head.back() == '\r' || head.back() == ' ')) head.remove_suffix(1);
  constexpr std::string_view kRef = "ref: refs/heads/";
  if (head.substr(0, kRef.size()) == kRef) return std::string(head.substr(kRef.size()));
  if (head.size() >= 7 && head.find_first_not_of("0123456789abcdef") == std::string_view::npos) return std::string(head.substr(0, 7));
  return "";
}

std::string status_line(const StatusFacts& facts) {
  const auto& c = facts.context;
  std::string first = joined({c.model, facts.project, facts.branch, c.context_percent ? std::to_string(*c.context_percent) + "% context" : ""});
  std::string second = joined({
      "argus",
      facts.indexed ? counted(facts.files, "file indexed", "files indexed") : "no index yet",
      facts.usage.serving ? counted(facts.usage.session, "call this session", "calls this session") : "not serving this session",
      counted(facts.usage.today, "call today", "today"),
  });
  return first + "\n" + second;
}

std::string run_status_line(port::Files& files, const port::Clock& clock, std::string_view input, const std::string& cache,
                            const std::vector<std::int64_t>& ancestors) {
  std::string error;
  const auto context = parse_status_context(input, error);
  if (!context) return "argus: " + error;
  const std::string calls = cache.empty() ? std::string() : cache + "/" + std::string(calls_directory);
  // One run at a time for a session: a second that finds the first still going gives way.
  std::unique_ptr<port::FileLock> held;
  if (!calls.empty() && !context->session.empty()) {
    std::string name = context->session;
    for (char& c : name) {
      const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
      if (!plain) c = '_';
    }
    try {
      files.make_directories(calls);
      held = files.lock(calls + "/statusline-" + name + ".lock", std::chrono::milliseconds(0));
    } catch (const std::exception&) {
      // A log that cannot be reached leaves the counts to the server's record.
    }
    if (!held && files.stat(calls).directory) return "argus: status line busy";
  }

  StatusFacts facts;
  facts.context = *context;
  const std::string root = index::find_root(files, context->directory);
  facts.project = root.substr(root.find_last_of('/') + 1);
  try {
    facts.branch = branch_of(files.read(root + "/.git/HEAD", 256).value_or(""));
  } catch (const std::exception&) {
  }
  if (!cache.empty()) {
    const std::string directory = store::store_directory(cache, root);
    store::Store store(files, directory, root);
    const auto snapshot = store.snapshot();
    facts.indexed = snapshot->generation() > 0;
    facts.files = snapshot->file_count();
    const std::int64_t now = clock.wall_seconds();
    const std::int64_t day = local_day(now, clock.utc_offset(now));
    facts.usage = read_usage(files, directory, ancestors, day);
    if (!context->session.empty()) {
      const auto counts = count_calls(files, calls, context->session, root, day);
      facts.usage.session = counts.session;
      facts.usage.today = counts.today;
      facts.usage.serving = facts.usage.serving || counts.session > 0;
    }
  }
  return status_line(facts);
}

}  // namespace argus::mcp

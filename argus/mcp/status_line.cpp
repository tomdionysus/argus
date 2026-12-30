//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/status_line.h"

#include <vector>

#include "argus/mcp/json.h"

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

}  // namespace argus::mcp

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/setup/claude.h"

#include <chrono>
#include <utility>

#include "argus/mcp/json.h"

namespace argus::setup {

namespace {

using namespace std::chrono_literals;

constexpr auto kClaudeDeadline = 60s;
constexpr std::size_t kMaxOutput = 64 * 1024;
constexpr std::size_t kMaxSettings = 4 << 20;

bool blank(std::string_view text) { return text.find_first_not_of(" \t\r\n") == std::string_view::npos; }

std::string trimmed(std::string text) {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
  return text;
}

// What claude mcp remove writes to stderr when there was nothing to remove (2.1.358): 'No MCP
// server named "argus" in user scope'. Older wordings said "not found" or "found with name".
bool says_not_found(const port::ProcessResult& result) {
  const std::string text = result.err + result.out;
  return text.find("No MCP server named") != std::string::npos || (text.find("No ") != std::string::npos && text.find("found") != std::string::npos);
}

// What a failed claude said, stderr first, on one line for the report.
std::string why(const port::ProcessResult& result) {
  std::string text = trimmed(blank(result.err) ? result.out : result.err);
  for (char& c : text)
    if (c == '\n' || c == '\r') c = ' ';
  if (!text.empty()) return ": " + text;
  if (result.timed_out) return ": over a minute";
  return result.status >= 0 ? ": exit status " + std::to_string(result.status) : "";
}

// Rebuilds an object with one member replaced (or appended), keeping the others in place.
mcp::Json with_member(const mcp::Json& object, const std::string& name, mcp::Json value) {
  mcp::Json out = mcp::Json::object();
  bool placed = false;
  for (const auto& [key, member] : object.members()) {
    if (key == name) {
      if (!placed) out.set(key, value);
      placed = true;
    } else {
      out.set(key, member);
    }
  }
  if (!placed) out.set(name, std::move(value));
  return out;
}

}  // namespace

std::optional<SettingsEdit> edit_allow_rule(std::string_view settings, bool add, std::string& error) {
  mcp::Json root = mcp::Json::object();
  if (!blank(settings)) {
    auto parsed = mcp::parse_json(settings, error);
    if (!parsed) {
      error = "the settings are not JSON: " + error;
      return std::nullopt;
    }
    if (!parsed->is_object()) {
      error = "the settings are not a JSON object";
      return std::nullopt;
    }
    root = std::move(*parsed);
  }
  const mcp::Json* permissions = root.find("permissions");
  if (permissions && !permissions->is_object()) {
    error = "the settings' permissions are not an object";
    return std::nullopt;
  }
  const mcp::Json* allow = permissions ? permissions->find("allow") : nullptr;
  if (allow && !allow->is_array()) {
    error = "the settings' permissions.allow is not a list";
    return std::nullopt;
  }
  const auto is_rule = [](const mcp::Json& item) { return item.is_string() && item.text() == allow_rule; };
  mcp::Json list = mcp::Json::array();
  bool present = false;
  if (allow) {
    for (const auto& item : allow->items()) {
      if (is_rule(item)) {
        present = true;
        if (!add) continue;
      }
      list.push(item);
    }
  }
  if (add == present) return SettingsEdit{std::string(settings), false};
  if (add) list.push(mcp::Json::string(std::string(allow_rule)));
  const mcp::Json updated = with_member(permissions ? *permissions : mcp::Json::object(), "allow", std::move(list));
  return SettingsEdit{mcp::write_json_indented(with_member(root, "permissions", updated)) + "\n", true};
}

std::optional<std::string> claude_settings_path(const port::Environment& environment) {
  const auto config = environment.variable("CLAUDE_CONFIG_DIR");
  if (config && !config->empty() && config->front() == '/') return *config + "/settings.json";
  const auto home = environment.variable("HOME");
  if (home && !home->empty() && home->front() == '/') return *home + "/.claude/settings.json";
  return std::nullopt;
}

SetupReport setup_claude(port::Process& process, port::Files& files, const SetupRequest& request) {
  SetupReport report;
  const auto fail = [&](std::string line) {
    report.ok = false;
    report.lines.push_back(std::move(line));
    return report;
  };
  const auto claude = [&](std::vector<std::string> argv) { return process.run(argv, request.directory, kClaudeDeadline, kMaxOutput); };

  const auto removed = claude({"claude", "mcp", "remove", "argus", "--scope", "user"});
  if (!removed.started) return fail("claude is not on the PATH; install Claude Code, or run this where `claude` runs");
  if (removed.timed_out) return fail("claude mcp remove took over a minute; nothing else was changed");
  if (request.remove) {
    if (removed.status == 0) {
      report.lines.push_back("unregistered the argus MCP server (user scope)");
    } else if (says_not_found(removed)) {
      report.lines.push_back("no argus MCP server was registered at user scope");
    } else {
      return fail("claude mcp remove failed" + why(removed) + "; the settings were not changed");
    }
  } else {
    mcp::Json server = mcp::Json::object();
    server.set("type", mcp::Json::string("stdio"));
    server.set("command", mcp::Json::string(request.executable));
    server.set("args", mcp::Json::array({mcp::Json::string("mcp")}));
    server.set("alwaysLoad", mcp::Json::boolean(true));
    const auto added = claude({"claude", "mcp", "add-json", "--scope", "user", "argus", mcp::write_json(server)});
    if (!added.started || added.timed_out || added.status != 0) {
      return fail("claude mcp add-json failed" + why(added) + "; the settings were not changed");
    }
    report.lines.push_back("registered the argus MCP server at user scope, alwaysLoad, as " + request.executable);
  }

  const auto before = files.read(request.settings, kMaxSettings + 1);
  const std::string text = before.value_or("");
  const std::string by_hand = std::string(request.remove ? "remove " : "add ") + "\"" + std::string(allow_rule) + "\" " + (request.remove ? "from" : "to") +
                              " permissions.allow in " + request.settings + " by hand";
  if (text.size() > kMaxSettings) return fail(request.settings + " is over 4 MiB; " + by_hand);
  std::string error;
  const auto edit = edit_allow_rule(text, !request.remove, error);
  if (!edit) return fail(request.settings + ": " + error + "; " + by_hand);
  if (!edit->changed) {
    report.lines.push_back(std::string("the allow rule ") + std::string(allow_rule) + (request.remove ? " was not in " : " was already in ") +
                           request.settings);
  } else {
    if (before) files.write_atomic(request.settings + ".argus.bak", *before);
    const auto slash = request.settings.rfind('/');
    if (slash != std::string::npos && slash > 0) files.make_directories(request.settings.substr(0, slash));
    files.write_atomic(request.settings, edit->text);
    report.lines.push_back(std::string(request.remove ? "removed the allow rule " : "added the allow rule ") + std::string(allow_rule) +
                           (request.remove ? " from " : " to ") + request.settings +
                           (before ? " (the file as it was: " + request.settings + ".argus.bak)" : ""));
  }
  report.lines.push_back(request.remove ? "restart Claude Code sessions to drop the tools" : "restart Claude Code sessions to load the tools");
  return report;
}

}  // namespace argus::setup

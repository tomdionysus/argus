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

mcp::Json without_member(const mcp::Json& object, std::string_view name) {
  mcp::Json out = mcp::Json::object();
  for (const auto& [key, member] : object.members())
    if (key != name) out.set(key, member);
  return out;
}

// The settings as an object; empty text is an empty object.
std::optional<mcp::Json> settings_object(std::string_view settings, std::string& error) {
  if (blank(settings)) return mcp::Json::object();
  auto parsed = mcp::parse_json(settings, error);
  if (!parsed) {
    error = "the settings are not JSON: " + error;
    return std::nullopt;
  }
  if (!parsed->is_object()) {
    error = "the settings are not a JSON object";
    return std::nullopt;
  }
  return parsed;
}

constexpr std::string_view kStatusLineVerb = " statusline";

// Whether a statusLine runs `argus statusline`, from whatever path, quoted or not.
bool is_argus_status_line(const mcp::Json& value) {
  const mcp::Json* command = value.is_object() ? value.find("command") : nullptr;
  if (!command || !command->is_string()) return false;
  std::string_view text = command->text();
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  if (!text.ends_with(kStatusLineVerb)) return false;
  text.remove_suffix(kStatusLineVerb.size());
  if (text.size() >= 2 && text.front() == '\'' && text.back() == '\'') text = text.substr(1, text.size() - 2);
  return text == "argus" || text.ends_with("/argus");
}

bool shell_safe(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::string_view("/._-+,:@%").find(c) != std::string_view::npos;
}

// A path as one word for the shell, quoted only where it needs to be.
std::string shell_word(std::string_view path) {
  bool safe = !path.empty();
  for (char c : path) safe = safe && shell_safe(c);
  if (safe) return std::string(path);
  std::string quoted = "'";
  for (char c : path) quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return quoted + "'";
}

}  // namespace

std::optional<SettingsEdit> edit_allow_rule(std::string_view settings, bool add, std::string& error) {
  auto object = settings_object(settings, error);
  if (!object) return std::nullopt;
  const mcp::Json root = std::move(*object);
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
  if (add == present) return SettingsEdit{std::string(settings), false, {}};
  if (add) list.push(mcp::Json::string(std::string(allow_rule)));
  const mcp::Json updated = with_member(permissions ? *permissions : mcp::Json::object(), "allow", std::move(list));
  return SettingsEdit{mcp::write_json_indented(with_member(root, "permissions", updated)) + "\n", true, {}};
}

std::string status_line_command(std::string_view executable) { return shell_word(executable) + std::string(kStatusLineVerb); }

std::optional<SettingsEdit> edit_status_line(std::string_view settings, bool add, std::string_view command, std::string& error) {
  auto object = settings_object(settings, error);
  if (!object) return std::nullopt;
  const mcp::Json root = std::move(*object);
  const mcp::Json* current = root.find("statusLine");
  const SettingsEdit unchanged{std::string(settings), false, {}};
  if (current && !is_argus_status_line(*current)) {
    const mcp::Json* theirs = current->is_object() ? current->find("command") : nullptr;
    const std::string what = theirs && theirs->is_string() ? theirs->text() : mcp::write_json(*current);
    SettingsEdit left = unchanged;
    left.note = "another status line is set (" + what + "), so it was left" +
                (add ? "; to use Argus's, set statusLine.command to \"" + std::string(command) + "\" by hand" : std::string());
    return left;
  }
  if (!add) {
    if (!current) return unchanged;
    return SettingsEdit{mcp::write_json_indented(without_member(root, "statusLine")) + "\n", true, {}};
  }
  mcp::Json wanted = mcp::Json::object();
  wanted.set("type", mcp::Json::string("command"));
  wanted.set("command", mcp::Json::string(std::string(command)));
  wanted.set("refreshInterval", mcp::Json::number(10));
  if (current && mcp::write_json(*current) == mcp::write_json(wanted)) return unchanged;
  return SettingsEdit{mcp::write_json_indented(with_member(root, "statusLine", std::move(wanted))) + "\n", true, {}};
}

std::string skill_path(std::string_view settings) {
  const auto slash = settings.rfind('/');
  const std::string_view directory = slash == std::string_view::npos ? std::string_view(".") : settings.substr(0, slash);
  return std::string(directory) + "/skills/argus/SKILL.md";
}

std::string skill_text(std::string_view executable) {
  const std::string command = shell_word(executable);
  return "---\n"
         "name: argus\n"
         "description: Run the argus CLI in this project: /argus index builds or refreshes the index, and /argus status, gc, map, find, show, "
         "brief, refs and grep do what the command line does.\n"
         "argument-hint: \"[index | status | gc | map | find | show | brief | refs | grep] [arguments]\"\n"
         "disable-model-invocation: true\n"
         "allowed-tools: Bash(" +
         command +
         " *)\n"
         "---\n" +
         std::string(skill_marker) +
         "\n\n"
         "Run `" +
         command + " $ARGUMENTS` with Bash, in the project's directory. With no arguments, run `" + command +
         " index`.\n\n"
         "Then show what it printed, exactly as printed, in a code block, and nothing more: no summary, no comment and no next step. If it "
         "failed, show what it printed and its exit status.\n";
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
  const auto allowed = edit_allow_rule(text, !request.remove, error);
  if (!allowed) return fail(request.settings + ": " + error + "; " + by_hand);
  const std::string command = status_line_command(request.executable);
  const auto lined = edit_status_line(allowed->text, !request.remove, command, error);
  if (!lined) return fail(request.settings + ": " + error + "; " + by_hand);

  if (!allowed->changed) {
    report.lines.push_back(std::string("the allow rule ") + std::string(allow_rule) + (request.remove ? " was not in " : " was already in ") +
                           request.settings);
  } else {
    report.lines.push_back(std::string(request.remove ? "removed the allow rule " : "added the allow rule ") + std::string(allow_rule) +
                           (request.remove ? " from " : " to ") + request.settings);
  }
  if (!lined->note.empty()) {
    report.lines.push_back(lined->note);
  } else if (!lined->changed) {
    report.lines.push_back(request.remove ? "no Argus status line was set" : "the status line was already " + command);
  } else {
    report.lines.push_back(request.remove ? "removed Argus's status line" : "set the status line to " + command);
  }
  if (allowed->changed || lined->changed) {
    if (before) files.write_atomic(request.settings + ".argus.bak", *before);
    const auto slash = request.settings.rfind('/');
    if (slash != std::string::npos && slash > 0) files.make_directories(request.settings.substr(0, slash));
    files.write_atomic(request.settings, lined->text);
    if (before) report.lines.push_back("the settings as they were: " + request.settings + ".argus.bak");
  }
  const std::string skill = skill_path(request.settings);
  const auto existing = files.read(skill, kMaxSettings + 1);
  const bool ours = existing && existing->find(skill_marker) != std::string::npos;
  if (existing && !ours) {
    report.lines.push_back(skill + " was not written by Argus, so it was left" + (request.remove ? "" : "; the slash command /argus is that file's"));
  } else if (request.remove) {
    if (ours) files.remove(skill);
    report.lines.push_back(ours ? "removed the slash command /argus (" + skill + ")" : "there was no /argus slash command to remove");
  } else {
    const std::string wanted = skill_text(request.executable);
    if (existing != wanted) {
      files.make_directories(skill.substr(0, skill.rfind('/')));
      files.write_atomic(skill, wanted);
    }
    report.lines.push_back("the slash command /argus runs " + shell_word(request.executable) + " <verb> (" + skill + ")");
  }
  report.lines.push_back(request.remove ? "restart Claude Code sessions to drop the tools" : "restart Claude Code sessions to load the tools");
  return report;
}

}  // namespace argus::setup

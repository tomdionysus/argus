//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Setting Argus up in Claude Code, and taking it out again, in one step: the MCP server
// registered at user scope with alwaysLoad, through `claude mcp`, never by editing Claude
// Code's own state; and the allow rule for its tools and its status line in Claude Code's user
// settings, edited in place with every other member kept in its order, the file as it was kept
// beside it. A status line that is not Argus's is never replaced or removed.
//
// Thread safety: none; one caller at a time. Waits: each `claude` run, at most a minute.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "argus/port/environment.h"
#include "argus/port/files.h"
#include "argus/port/process.h"

namespace argus::setup {

// Allows every Argus tool without a prompt.
inline constexpr std::string_view allow_rule = "mcp__argus__*";

struct SettingsEdit {
  std::string text;  // the settings to write; the input itself when nothing changed
  bool changed = false;
  std::string note;  // why something was left alone that the caller should hear of
};

// The settings with the allow rule added, or every copy of it removed. Empty text is an empty
// object. Nothing, with the reason in error, when the text is not JSON, or its permissions or
// their allow list have a shape it cannot extend.
std::optional<SettingsEdit> edit_allow_rule(std::string_view settings, bool add, std::string& error);

// The status line command for this binary: its absolute path, quoted for the shell where it
// needs to be, and `statusline`.
std::string status_line_command(std::string_view executable);

// The settings with statusLine set to command, refreshing every 10 s, or with Argus's status
// line removed. A status line whose command runs `argus statusline` from any path is Argus's,
// and is replaced in its place; any other is left, with a note. Nothing, with the reason in
// error, when the text is not a JSON object.
std::optional<SettingsEdit> edit_status_line(std::string_view settings, bool add, std::string_view command, std::string& error);

// The line that marks a SKILL.md as Argus's own, to rewrite or remove.
inline constexpr std::string_view skill_marker = "<!-- written by argus setup claude, which rewrites or removes it -->";

// Where the /argus slash command lives: the user skill beside the settings file.
std::string skill_path(std::string_view settings);

// The /argus skill: Claude runs this binary with the arguments typed, `index` with none, and shows
// its answer as it is. Only the user starts it, and it allows that one command.
std::string skill_text(std::string_view executable);

// Claude Code's user settings: $CLAUDE_CONFIG_DIR/settings.json when that is absolute, else
// ~/.claude/settings.json; nothing without a home.
std::optional<std::string> claude_settings_path(const port::Environment& environment);

struct SetupRequest {
  std::string executable;  // the absolute path the registration names
  std::string settings;    // Claude Code's user settings file
  std::string directory;   // where `claude` runs
  bool remove = false;
};

struct SetupReport {
  bool ok = true;
  std::vector<std::string> lines;  // what was done, a step a line
};

SetupReport setup_claude(port::Process& process, port::Files& files, const SetupRequest& request);

}  // namespace argus::setup

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Setting Argus up in Claude Code, and taking it out again, in one step: the MCP server
// registered at user scope with alwaysLoad, through `claude mcp`, never by editing Claude
// Code's own state; and the allow rule for its tools in Claude Code's user settings, edited in
// place with every other member kept in its order, the file as it was kept beside it.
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
};

// The settings with the allow rule added, or every copy of it removed. Empty text is an empty
// object. Nothing, with the reason in error, when the text is not JSON, or its permissions or
// their allow list have a shape it cannot extend.
std::optional<SettingsEdit> edit_allow_rule(std::string_view settings, bool add, std::string& error);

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

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include "argus/mcp/json.h"
#include "argus/setup/claude.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::setup {
namespace {

const std::string kSettings = "/home/u/.claude/settings.json";
const std::string kRemove = "claude mcp remove argus --scope user";
// What claude mcp remove writes to stderr, exiting 1, when there is nothing to remove (2.1.358).
const std::string kNotThere = "No MCP server named \"argus\" in user scope\n";
const std::string kAdd = R"j(claude mcp add-json --scope user argus {"type":"stdio","command":"/opt/argus/bin/argus","args":["mcp"],"alwaysLoad":true})j";

// The status line member setup writes, at the indentation of a top-level member.
const std::string kStatusLineMember =
    "  \"statusLine\": {\n    \"type\": \"command\",\n    \"command\": \"/opt/argus/bin/argus statusline\",\n    \"refreshInterval\": 10\n  }";
const std::string kOurs = "/opt/argus/bin/argus statusline";

SetupRequest request(bool remove = false) { return {"/opt/argus/bin/argus", kSettings, "/work", remove}; }

std::string joined(const SetupReport& report) {
  std::string out;
  for (const auto& line : report.lines) out += line + "\n";
  return out;
}

TEST(JsonIndented, WritesAsClaudeCodeDoes) {
  std::string error;
  const auto value = mcp::parse_json(R"j({"a":[],"b":{},"c":[1,"x"],"d":{"e":true,"f":null}})j", error);
  ASSERT_TRUE(value) << error;
  EXPECT_EQ(mcp::write_json_indented(*value),
            "{\n  \"a\": [],\n  \"b\": {},\n  \"c\": [\n    1,\n    \"x\"\n  ],\n  \"d\": {\n    \"e\": true,\n    \"f\": null\n  }\n}");
}

TEST(AllowRule, AddsTheRuleToNothingOrAnEmptyFile) {
  std::string error;
  for (const std::string text : {"", "  \n", "{}"}) {
    const auto edit = edit_allow_rule(text, true, error);
    ASSERT_TRUE(edit) << error;
    EXPECT_TRUE(edit->changed);
    EXPECT_EQ(edit->text, "{\n  \"permissions\": {\n    \"allow\": [\n      \"mcp__argus__*\"\n    ]\n  }\n}\n");
  }
}

TEST(AllowRule, KeepsEverythingElseInItsOrder) {
  std::string error;
  const auto edit = edit_allow_rule(R"j({"model":"opus","permissions":{"deny":["Bash(rm *)"],"allow":["Read"]},"env":{"A":"1"}})j", true, error);
  ASSERT_TRUE(edit) << error;
  EXPECT_TRUE(edit->changed);
  EXPECT_EQ(edit->text,
            "{\n  \"model\": \"opus\",\n  \"permissions\": {\n    \"deny\": [\n      \"Bash(rm *)\"\n    ],\n    \"allow\": [\n      \"Read\",\n"
            "      \"mcp__argus__*\"\n    ]\n  },\n  \"env\": {\n    \"A\": \"1\"\n  }\n}\n");
}

TEST(AllowRule, LeavesTheTextAloneWhenNothingChanges) {
  std::string error;
  const std::string has = "{ \"permissions\": { \"allow\": [\"mcp__argus__*\"] } }";
  const auto again = edit_allow_rule(has, true, error);
  ASSERT_TRUE(again) << error;
  EXPECT_FALSE(again->changed);
  EXPECT_EQ(again->text, has);
  const auto absent = edit_allow_rule(R"j({"model":"opus"})j", false, error);
  ASSERT_TRUE(absent) << error;
  EXPECT_FALSE(absent->changed);
  EXPECT_EQ(absent->text, R"j({"model":"opus"})j");
}

TEST(AllowRule, RemovesEveryCopyAndNothingElse) {
  std::string error;
  const auto edit = edit_allow_rule(R"j({"permissions":{"allow":["mcp__argus__*","Read","mcp__argus__*","mcp__argus__find"]}})j", false, error);
  ASSERT_TRUE(edit) << error;
  EXPECT_TRUE(edit->changed);
  EXPECT_EQ(edit->text, "{\n  \"permissions\": {\n    \"allow\": [\n      \"Read\",\n      \"mcp__argus__find\"\n    ]\n  }\n}\n");
}

TEST(AllowRule, RefusesSettingsItCannotEditSafely) {
  std::string error;
  EXPECT_FALSE(edit_allow_rule("{\"permissions\": ", true, error));
  EXPECT_NE(error.find("settings"), std::string::npos) << error;
  EXPECT_FALSE(edit_allow_rule("[]", true, error));
  EXPECT_FALSE(edit_allow_rule(R"j({"permissions":[]})j", true, error));
  EXPECT_FALSE(edit_allow_rule(R"j({"permissions":{"allow":"mcp__argus__*"}})j", true, error));
}

TEST(SettingsPath, FollowsClaudeConfigDirThenHome) {
  test::FakeEnvironment environment;
  EXPECT_FALSE(claude_settings_path(environment));
  environment.values["HOME"] = "/home/u";
  EXPECT_EQ(claude_settings_path(environment), "/home/u/.claude/settings.json");
  environment.values["CLAUDE_CONFIG_DIR"] = "relative";
  EXPECT_EQ(claude_settings_path(environment), "/home/u/.claude/settings.json");
  environment.values["CLAUDE_CONFIG_DIR"] = "/etc/claude";
  EXPECT_EQ(claude_settings_path(environment), "/etc/claude/settings.json");
}

TEST(SetupClaude, RegistersAtUserScopeWithAlwaysLoadThenAllows) {
  test::FakeProcess process;
  test::FakeFiles files;
  process.answer(kRemove, "", 1, kNotThere);
  process.answer(kAdd, "Added stdio MCP server argus to user config\n");
  files.put(kSettings, R"j({"model":"opus"})j");

  const SetupReport report = setup_claude(process, files, request());

  EXPECT_TRUE(report.ok) << joined(report);
  EXPECT_EQ(process.calls, (std::vector<std::string>{"/work: " + kRemove, "/work: " + kAdd}));
  EXPECT_EQ(files.bytes_of(kSettings),
            "{\n  \"model\": \"opus\",\n  \"permissions\": {\n    \"allow\": [\n      \"mcp__argus__*\"\n    ]\n  },\n" + kStatusLineMember + "\n}\n");
  EXPECT_EQ(files.bytes_of(kSettings + ".argus.bak"), R"j({"model":"opus"})j") << "the settings as they were";
  EXPECT_NE(joined(report).find("status line"), std::string::npos) << joined(report);
  EXPECT_NE(joined(report).find("registered"), std::string::npos) << joined(report);
  EXPECT_NE(joined(report).find("restart"), std::string::npos) << joined(report);
}

TEST(SetupClaude, MakesTheSettingsFileWhenThereIsNone) {
  test::FakeProcess process;
  test::FakeFiles files;
  process.answer(kRemove, "", 1);
  process.answer(kAdd, "");

  const SetupReport report = setup_claude(process, files, request());

  EXPECT_TRUE(report.ok) << joined(report);
  EXPECT_EQ(files.bytes_of(kSettings), "{\n  \"permissions\": {\n    \"allow\": [\n      \"mcp__argus__*\"\n    ]\n  },\n" + kStatusLineMember + "\n}\n");
  EXPECT_FALSE(files.has(kSettings + ".argus.bak"));
}

TEST(SetupClaude, StopsBeforeTheSettingsWhenRegistrationFails) {
  test::FakeProcess process;
  test::FakeFiles files;
  process.answer(kRemove, "", 1);
  process.answer(kAdd, "", 1, "error: something\n");
  files.put(kSettings, "{}");

  const SetupReport report = setup_claude(process, files, request());

  EXPECT_FALSE(report.ok);
  EXPECT_EQ(files.bytes_of(kSettings), "{}");
  EXPECT_NE(joined(report).find("error: something"), std::string::npos) << joined(report);
}

TEST(SetupClaude, SaysWhenClaudeIsNotOnThePath) {
  test::FakeProcess process;  // answers nothing: not started
  test::FakeFiles files;

  const SetupReport report = setup_claude(process, files, request());

  EXPECT_FALSE(report.ok);
  EXPECT_NE(joined(report).find("claude"), std::string::npos) << joined(report);
  EXPECT_NE(joined(report).find("PATH"), std::string::npos) << joined(report);
  EXPECT_FALSE(files.has(kSettings));
}

TEST(SetupClaude, LeavesSettingsItCannotParse) {
  test::FakeProcess process;
  test::FakeFiles files;
  process.answer(kRemove, "", 1);
  process.answer(kAdd, "");
  files.put(kSettings, "{ broken");

  const SetupReport report = setup_claude(process, files, request());

  EXPECT_FALSE(report.ok);
  EXPECT_EQ(files.bytes_of(kSettings), "{ broken");
  EXPECT_NE(joined(report).find("mcp__argus__*"), std::string::npos) << "says what to add by hand: " << joined(report);
}

TEST(SetupClaude, RemovesTheRegistrationAndTheRule) {
  test::FakeProcess process;
  test::FakeFiles files;
  process.answer(kRemove, "Removed MCP server argus from user config\n");
  files.put(kSettings, R"j({"permissions":{"allow":["Read","mcp__argus__*"]},"statusLine":{"type":"command","command":"/opt/argus/bin/argus statusline"}})j");

  const SetupReport report = setup_claude(process, files, request(true));

  EXPECT_TRUE(report.ok) << joined(report);
  EXPECT_EQ(process.calls, (std::vector<std::string>{"/work: " + kRemove}));
  EXPECT_EQ(files.bytes_of(kSettings), "{\n  \"permissions\": {\n    \"allow\": [\n      \"Read\"\n    ]\n  }\n}\n");
}

TEST(SetupClaude, SaysWhyRemovingFailed) {
  test::FakeProcess process;
  test::FakeFiles files;
  process.answer(kRemove, "", 1, "EACCES: permission denied, open '/home/u/.claude.json'\n");
  files.put(kSettings, R"j({"permissions":{"allow":["mcp__argus__*"]}})j");

  const SetupReport report = setup_claude(process, files, request(true));

  EXPECT_FALSE(report.ok);
  EXPECT_NE(joined(report).find("permission denied"), std::string::npos) << joined(report);
}

TEST(SetupClaude, RemovingWhatIsNotThereIsNoError) {
  test::FakeProcess process;
  test::FakeFiles files;
  process.answer(kRemove, "", 1, kNotThere);

  const SetupReport report = setup_claude(process, files, request(true));

  EXPECT_TRUE(report.ok) << joined(report);
  EXPECT_FALSE(files.has(kSettings)) << "nothing to remove writes nothing";
}

TEST(StatusLineSetting, NamesThisBinaryByItsAbsolutePath) {
  EXPECT_EQ(status_line_command("/opt/argus/bin/argus"), "/opt/argus/bin/argus statusline");
  EXPECT_EQ(status_line_command("/Users/A User/bin/argus"), "'/Users/A User/bin/argus' statusline") << "quoted for the shell";
  EXPECT_EQ(status_line_command("/x/it's/argus"), "'/x/it'\\''s/argus' statusline");
}

TEST(StatusLineSetting, SetsItWhereThereIsNone) {
  std::string error;
  for (const std::string text : {"", "{}"}) {
    const auto edit = edit_status_line(text, true, kOurs, error);
    ASSERT_TRUE(edit) << error;
    EXPECT_TRUE(edit->changed);
    EXPECT_TRUE(edit->note.empty()) << edit->note;
    EXPECT_EQ(edit->text, "{\n" + kStatusLineMember + "\n}\n");
  }
}

TEST(StatusLineSetting, ReplacesAnOlderArgusStatusLineInPlace) {
  std::string error;
  for (const std::string old : {"argus statusline", "/usr/local/bin/argus statusline", "/opt/argus/bin/argus statusline"}) {
    const auto edit = edit_status_line(R"j({"model":"opus","statusLine":{"type":"command","command":")j" + old + R"j("},"env":{}})j", true, kOurs, error);
    ASSERT_TRUE(edit) << error;
    EXPECT_TRUE(edit->changed) << old;
    EXPECT_TRUE(edit->note.empty()) << edit->note;
    EXPECT_EQ(edit->text, "{\n  \"model\": \"opus\",\n" + kStatusLineMember + ",\n  \"env\": {}\n}\n") << old;
  }
}

TEST(StatusLineSetting, LeavesTheTextAloneWhenItIsAlreadyRight) {
  std::string error;
  const std::string has = R"j({"statusLine":{"type":"command","command":"/opt/argus/bin/argus statusline","refreshInterval":10}})j";
  const auto edit = edit_status_line(has, true, kOurs, error);
  ASSERT_TRUE(edit) << error;
  EXPECT_FALSE(edit->changed);
  EXPECT_EQ(edit->text, has);
}

TEST(StatusLineSetting, LeavesAnotherStatusLineAndSaysSo) {
  std::string error;
  for (const std::string theirs : {R"j({"statusLine":{"type":"command","command":"~/bin/my-line.sh"}})j", R"j({"statusLine":"odd"})j"}) {
    const auto added = edit_status_line(theirs, true, kOurs, error);
    ASSERT_TRUE(added) << error;
    EXPECT_FALSE(added->changed);
    EXPECT_EQ(added->text, theirs);
    EXPECT_NE(added->note.find("status line"), std::string::npos) << added->note;
    EXPECT_NE(added->note.find(kOurs), std::string::npos) << "says what to set by hand: " << added->note;
    const auto removed = edit_status_line(theirs, false, kOurs, error);
    ASSERT_TRUE(removed) << error;
    EXPECT_FALSE(removed->changed) << "never takes out another's";
    EXPECT_EQ(removed->text, theirs);
  }
}

TEST(StatusLineSetting, RemovesOnlyArgusOwn) {
  std::string error;
  const auto edit = edit_status_line(R"j({"model":"opus","statusLine":{"type":"command","command":"argus statusline"},"env":{}})j", false, kOurs, error);
  ASSERT_TRUE(edit) << error;
  EXPECT_TRUE(edit->changed);
  EXPECT_EQ(edit->text, "{\n  \"model\": \"opus\",\n  \"env\": {}\n}\n");
  const auto none = edit_status_line(R"j({"model":"opus"})j", false, kOurs, error);
  ASSERT_TRUE(none) << error;
  EXPECT_FALSE(none->changed);
}

TEST(StatusLineSetting, RefusesSettingsThatAreNotAnObject) {
  std::string error;
  EXPECT_FALSE(edit_status_line("{ broken", true, kOurs, error));
  EXPECT_FALSE(edit_status_line("[]", true, kOurs, error));
}

TEST(SetupClaude, LeavesAnotherStatusLineButStillAllows) {
  test::FakeProcess process;
  test::FakeFiles files;
  process.answer(kRemove, "", 1, kNotThere);
  process.answer(kAdd, "");
  files.put(kSettings, R"j({"statusLine":{"type":"command","command":"~/bin/my-line.sh"}})j");

  const SetupReport report = setup_claude(process, files, request());

  EXPECT_TRUE(report.ok) << joined(report);
  EXPECT_EQ(files.bytes_of(kSettings),
            "{\n  \"statusLine\": {\n    \"type\": \"command\",\n    \"command\": \"~/bin/my-line.sh\"\n  },\n  \"permissions\": {\n    \"allow\": [\n"
            "      \"mcp__argus__*\"\n    ]\n  }\n}\n");
  EXPECT_NE(joined(report).find("~/bin/my-line.sh"), std::string::npos) << joined(report);
}

const std::string kSkill = "/home/u/.claude/skills/argus/SKILL.md";

TEST(SlashCommand, LivesBesideTheSettings) {
  EXPECT_EQ(skill_path(kSettings), kSkill);
  EXPECT_EQ(skill_path("/etc/claude/settings.json"), "/etc/claude/skills/argus/SKILL.md");
}

TEST(SlashCommand, RunsThisBinaryWithTheArgumentsAndAllowsNothingElse) {
  const std::string text = skill_text("/opt/argus/bin/argus");
  EXPECT_EQ(text.rfind("---\nname: argus\n", 0), 0u) << "the frontmatter comes first: " << text;
  EXPECT_NE(text.find("\ndisable-model-invocation: true\n"), std::string::npos) << "only the user starts it: " << text;
  EXPECT_NE(text.find("\nallowed-tools: Bash(/opt/argus/bin/argus *)\n"), std::string::npos) << text;
  EXPECT_NE(text.find("\nargument-hint: "), std::string::npos) << text;
  EXPECT_NE(text.find("`/opt/argus/bin/argus $ARGUMENTS`"), std::string::npos) << text;
  EXPECT_NE(text.find("`/opt/argus/bin/argus index`"), std::string::npos) << "no arguments means index: " << text;
  EXPECT_NE(text.find(std::string(skill_marker)), std::string::npos) << text;
  EXPECT_NE(skill_text("/Users/A User/argus").find("Bash('/Users/A User/argus' *)"), std::string::npos) << "quoted for the shell";
}

TEST(SetupClaude, WritesTheSlashCommand) {
  test::FakeProcess process;
  test::FakeFiles files;
  process.answer(kRemove, "", 1, kNotThere);
  process.answer(kAdd, "");

  const SetupReport report = setup_claude(process, files, request());

  EXPECT_TRUE(report.ok) << joined(report);
  ASSERT_TRUE(files.has(kSkill));
  EXPECT_EQ(files.bytes_of(kSkill), skill_text("/opt/argus/bin/argus"));
  EXPECT_NE(joined(report).find("the slash command /argus"), std::string::npos) << joined(report);
}

TEST(SetupClaude, RewritesItsOwnSlashCommandAndLeavesAnyOther) {
  test::FakeProcess process;
  process.answer(kRemove, "", 1, kNotThere);
  process.answer(kAdd, "");
  {
    test::FakeFiles files;
    files.put(kSkill, "---\nname: argus\n---\n" + std::string(skill_marker) + "\nan older one\n");
    EXPECT_TRUE(setup_claude(process, files, request()).ok);
    EXPECT_EQ(files.bytes_of(kSkill), skill_text("/opt/argus/bin/argus"));
  }
  {
    test::FakeFiles files;
    const std::string theirs = "---\nname: argus\n---\nsomeone else's\n";
    files.put(kSkill, theirs);
    const SetupReport report = setup_claude(process, files, request());
    EXPECT_TRUE(report.ok) << joined(report);
    EXPECT_EQ(files.bytes_of(kSkill), theirs);
    EXPECT_NE(joined(report).find(kSkill), std::string::npos) << "says it was left: " << joined(report);
  }
}

TEST(SetupClaude, RemovesOnlyItsOwnSlashCommand) {
  test::FakeProcess process;
  process.answer(kRemove, "Removed MCP server argus from user config\n");
  {
    test::FakeFiles files;
    files.put(kSkill, skill_text("/opt/argus/bin/argus"));
    const SetupReport report = setup_claude(process, files, request(true));
    EXPECT_TRUE(report.ok) << joined(report);
    EXPECT_FALSE(files.has(kSkill));
  }
  {
    test::FakeFiles files;
    files.put(kSkill, "someone else's\n");
    EXPECT_TRUE(setup_claude(process, files, request(true)).ok);
    EXPECT_EQ(files.bytes_of(kSkill), "someone else's\n");
  }
}

}  // namespace
}  // namespace argus::setup

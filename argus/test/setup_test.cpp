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
  EXPECT_EQ(files.bytes_of(kSettings), "{\n  \"model\": \"opus\",\n  \"permissions\": {\n    \"allow\": [\n      \"mcp__argus__*\"\n    ]\n  }\n}\n");
  EXPECT_EQ(files.bytes_of(kSettings + ".argus.bak"), R"j({"model":"opus"})j") << "the settings as they were";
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
  EXPECT_EQ(files.bytes_of(kSettings), "{\n  \"permissions\": {\n    \"allow\": [\n      \"mcp__argus__*\"\n    ]\n  }\n}\n");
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
  files.put(kSettings, R"j({"permissions":{"allow":["Read","mcp__argus__*"]}})j");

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

}  // namespace
}  // namespace argus::setup

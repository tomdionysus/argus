//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/usage.h"

#include <gtest/gtest.h>

#include "argus/mcp/call_log.h"
#include "argus/mcp/status_line.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::mcp {
namespace {

const std::string kStore = "/cache/argus/0123456789abcdef";
const std::string kSessions = kStore + "/sessions";

std::int64_t today(const test::FakeClock& clock) { return local_day(clock.wall_seconds(), 0); }

void put_record(test::FakeFiles& files, const std::string& name, const SessionRecord& record) { files.put(kSessions + "/" + name, format_session(record)); }

SessionRecord record_of(test::FakeFiles& files, const std::string& name) {
  const auto bytes = files.read(kSessions + "/" + name, 4096);
  EXPECT_TRUE(bytes.has_value()) << name;
  const auto record = parse_session(bytes.value_or(""));
  EXPECT_TRUE(record.has_value()) << name;
  return record.value_or(SessionRecord{});
}

TEST(Usage, ASessionRecordRoundTrips) {
  const SessionRecord record{100, 1'798'502'400, 20816, 3, 41, true};
  const auto back = parse_session(format_session(record));
  ASSERT_TRUE(back.has_value());
  EXPECT_EQ(back->parent, 100);
  EXPECT_EQ(back->started, 1'798'502'400);
  EXPECT_EQ(back->day, 20816);
  EXPECT_EQ(back->today, 3u);
  EXPECT_EQ(back->total, 41u);
  EXPECT_TRUE(back->ended);
  EXPECT_FALSE(parse_session("").has_value());
  EXPECT_FALSE(parse_session("not a record\n").has_value());
  EXPECT_FALSE(parse_session("argus-session 1\nparent x\n").has_value());
}

TEST(Usage, TheLocalDayFollowsTheOffset) {
  EXPECT_EQ(local_day(0, 0), 0);
  EXPECT_EQ(local_day(86'399, 0), 0);
  EXPECT_EQ(local_day(86'400, 0), 1);
  EXPECT_EQ(local_day(86'399, 3'600), 1);  // an hour east of UTC, midnight has passed
  EXPECT_EQ(local_day(3'599, -3'600), -1);
  EXPECT_EQ(local_day(1'798'502'400, 0), 20'816);  // 2026-12-29
}

TEST(Usage, ALogStartsAtNoCallsAndCountsEach) {
  test::FakeFiles files;
  test::FakeClock clock;
  SessionLog log(files, clock, kStore, 200, 100);
  auto record = record_of(files, "200");
  EXPECT_EQ(record.parent, 100);
  EXPECT_EQ(record.started, clock.wall_seconds());
  EXPECT_EQ(record.day, today(clock));
  EXPECT_EQ(record.total, 0u);
  EXPECT_FALSE(record.ended);
  log.count();
  log.count();
  record = record_of(files, "200");
  EXPECT_EQ(record.today, 2u);
  EXPECT_EQ(record.total, 2u);
  log.end();
  EXPECT_TRUE(record_of(files, "200").ended);
}

TEST(Usage, ALogReplacesAReusedRecordAndRemovesEarlierDays) {
  test::FakeFiles files;
  test::FakeClock clock;
  const std::int64_t day = today(clock);
  put_record(files, "200", {77, 1, day, 9, 9, true});      // a dead session's, whose process id came round again
  put_record(files, "300", {78, 1, day - 1, 4, 4, true});  // yesterday's
  put_record(files, "301", {79, 1, day, 5, 5, true});      // today's, of another session
  files.put(kSessions + "/junk", "not a record");
  SessionLog log(files, clock, kStore, 200, 100);
  EXPECT_EQ(record_of(files, "200").total, 0u);
  EXPECT_EQ(record_of(files, "200").parent, 100);
  EXPECT_FALSE(files.has(kSessions + "/300"));
  EXPECT_TRUE(files.has(kSessions + "/301"));
  EXPECT_FALSE(files.has(kSessions + "/junk"));
}

// The design: a server resumed by a new binary keeps the session's record, with its counts.
TEST(Usage, AResumedLogKeepsItsRecord) {
  test::FakeFiles files;
  test::FakeClock clock;
  {
    SessionLog before(files, clock, kStore, 200, 100);
    before.count();
    before.count();
  }
  clock.set_wall(clock.wall_seconds() + 60);
  SessionLog after(files, clock, kStore, 200, 100, true);
  EXPECT_EQ(record_of(files, "200").total, 2u);
  EXPECT_EQ(record_of(files, "200").started, clock.wall_seconds() - 60);
  after.count();
  EXPECT_EQ(record_of(files, "200").total, 3u);
  // A record of another parent is not this session's, resumed or not.
  put_record(files, "201", {77, 1, today(clock), 9, 9, false});
  SessionLog other(files, clock, kStore, 201, 100, true);
  EXPECT_EQ(record_of(files, "201").total, 0u);
}

TEST(Usage, TodaysCountStartsAgainAtMidnight) {
  test::FakeFiles files;
  test::FakeClock clock;
  SessionLog log(files, clock, kStore, 200, 100);
  log.count();
  clock.set_wall(clock.wall_seconds() + 86'400);
  log.count();
  const auto record = record_of(files, "200");
  EXPECT_EQ(record.day, today(clock));
  EXPECT_EQ(record.today, 1u);
  EXPECT_EQ(record.total, 2u);
}

TEST(Usage, TheNearestAncestorWithALiveRecordIsTheSession) {
  test::FakeFiles files;
  test::FakeClock clock;
  const std::int64_t day = today(clock);
  put_record(files, "201", {100, 10, day, 5, 7, false});    // this session's server, child of claude (100)
  put_record(files, "202", {50, 10, day, 3, 3, false});     // a server whose parent is the shell claude runs in
  put_record(files, "203", {60, 10, day, 2, 2, true});      // a session over today
  put_record(files, "204", {61, 10, day - 1, 6, 6, true});  // one of yesterday's, not yet removed
  // The status line runs in a shell (90) that claude (100) started, in a terminal's shell (50).
  const auto usage = read_usage(files, kStore, {90, 100, 50, 1}, day);
  EXPECT_TRUE(usage.serving);
  EXPECT_EQ(usage.session, 7u);
  EXPECT_EQ(usage.today, 10u);
}

TEST(Usage, AnEndedOrMissingSessionIsNotServing) {
  test::FakeFiles files;
  test::FakeClock clock;
  const std::int64_t day = today(clock);
  auto usage = read_usage(files, kStore, {100, 1}, day);  // no records at all
  EXPECT_FALSE(usage.serving);
  EXPECT_EQ(usage.session, 0u);
  EXPECT_EQ(usage.today, 0u);
  put_record(files, "201", {100, 10, day, 4, 4, true});
  usage = read_usage(files, kStore, {100, 1}, day);
  EXPECT_FALSE(usage.serving);
  EXPECT_EQ(usage.today, 4u);
}

TEST(Usage, OfTwoLiveRecordsOfOneParentTheLaterStartedWins) {
  test::FakeFiles files;
  test::FakeClock clock;
  const std::int64_t day = today(clock);
  put_record(files, "201", {100, 20, day, 2, 2, false});
  put_record(files, "202", {100, 10, day, 9, 9, false});  // a server that died without ending
  const auto usage = read_usage(files, kStore, {100}, day);
  EXPECT_TRUE(usage.serving);
  EXPECT_EQ(usage.session, 2u);
  EXPECT_EQ(usage.today, 11u);
}

TEST(StatusLine, ReadsWhatClaudeCodeGives) {
  std::string error;
  auto context = parse_status_context(R"({"session_id":"x","cwd":"/elsewhere","workspace":{"current_dir":"/w/r/net","project_dir":"/w/r"},)"
                                      R"("model":{"id":"m","display_name":"Opus 5.5"},"context_window":{"used_percentage":41.6}})",
                                      error);
  ASSERT_TRUE(context.has_value()) << error;
  EXPECT_EQ(context->directory, "/w/r");  // the project the server serves, not the shell's directory
  EXPECT_EQ(context->model, "Opus 5.5");
  EXPECT_EQ(context->context_percent, 42);
  EXPECT_EQ(context->session, "x");
  context = parse_status_context(R"({"cwd":"/elsewhere","workspace":{"current_dir":"/w/r/net"}})", error);
  ASSERT_TRUE(context.has_value()) << error;
  EXPECT_EQ(context->directory, "/w/r/net");
  context = parse_status_context(R"({"cwd":"/w/r"})", error);
  ASSERT_TRUE(context.has_value()) << error;
  EXPECT_EQ(context->directory, "/w/r");
  EXPECT_EQ(context->model, "");
  EXPECT_FALSE(context->context_percent.has_value());
  EXPECT_FALSE(parse_status_context(R"({"model":{}})", error).has_value());
  EXPECT_FALSE(parse_status_context("not json", error).has_value());
}

TEST(StatusLine, ReadsTheBranchFromHead) {
  EXPECT_EQ(branch_of("ref: refs/heads/develop\n"), "develop");
  EXPECT_EQ(branch_of("ref: refs/heads/feature/status-line\n"), "feature/status-line");
  EXPECT_EQ(branch_of("4f1e2d3c4b5a69788796a5b4c3d2e1f00112233\n"), "4f1e2d3");
  EXPECT_EQ(branch_of(""), "");
}

TEST(StatusLine, ShowsTheIndexAndTheCalls) {
  StatusFacts facts;
  facts.context = {"/w/r/net", "Opus 5.5", 42, ""};
  facts.project = "r";
  facts.branch = "develop";
  facts.indexed = true;
  facts.files = 12'345;
  facts.usage = {true, 1, 40};
  EXPECT_EQ(status_line(facts),
            "Opus 5.5 \xC2\xB7 r \xC2\xB7 develop \xC2\xB7 42% context\n"
            "argus \xC2\xB7 12,345 files indexed \xC2\xB7 1 call this session \xC2\xB7 40 today");
}

TEST(StatusLine, SaysWhenThereIsNoIndexOrNoServer) {
  StatusFacts facts;
  facts.context = {"/w/r", "", std::nullopt, ""};
  facts.project = "r";
  facts.usage = {false, 0, 1};
  EXPECT_EQ(status_line(facts),
            "r\n"
            "argus \xC2\xB7 no index yet \xC2\xB7 not serving this session \xC2\xB7 1 call today");
}

// The design: with a session id, the counts are the call log's, so the command line's calls in a
// worktree count; the server's record still says whether a server serves the session.
TEST(StatusLine, CountsFromTheCallLogWhenGivenTheSession) {
  test::FakeFiles files;
  test::FakeClock clock;
  files.put("/w/r/.git/HEAD", "ref: refs/heads/develop\n");
  CallLog log(files, clock, "/cache/argus/calls");
  CallEntry e;
  e.via = "mcp";
  e.root = "/w/r";
  e.tool = "find";
  e.session = "s1";
  log.record(e);
  e.via = "cli";
  e.root = "/w/r/build/wt-row1";
  log.record(e);
  e.session = "s2";
  e.root = "/w/r";
  log.record(e);
  const std::string input = R"({"session_id":"s1","workspace":{"project_dir":"/w/r"}})";
  EXPECT_EQ(run_status_line(files, clock, input, "/cache/argus", {}),
            "r \xC2\xB7 develop\nargus \xC2\xB7 no index yet \xC2\xB7 2 calls this session \xC2\xB7 3 today");
  // A session with no calls and no server says so.
  EXPECT_EQ(run_status_line(files, clock, R"({"session_id":"s9","cwd":"/w/r"})", "/cache/argus", {}),
            "r \xC2\xB7 develop\nargus \xC2\xB7 no index yet \xC2\xB7 not serving this session \xC2\xB7 3 today");
  // Without a session id the counts are the server's record, as before.
  EXPECT_EQ(run_status_line(files, clock, R"({"cwd":"/w/r"})", "/cache/argus", {}),
            "r \xC2\xB7 develop\nargus \xC2\xB7 no index yet \xC2\xB7 not serving this session \xC2\xB7 0 today");
}

TEST(StatusLine, ASecondRunForTheSessionGivesWay) {
  test::FakeFiles files;
  test::FakeClock clock;
  files.hold_lock("/cache/argus/calls/statusline-s1.lock", true);
  EXPECT_EQ(run_status_line(files, clock, R"({"session_id":"s1","cwd":"/w/r"})", "/cache/argus", {}), "argus: status line busy");
  // A session id is never a path.
  files.hold_lock("/cache/argus/calls/statusline-___x.lock", true);
  EXPECT_EQ(run_status_line(files, clock, R"({"session_id":"../x","cwd":"/w/r"})", "/cache/argus", {}), "argus: status line busy");
  EXPECT_NE(run_status_line(files, clock, R"({"session_id":"s2","cwd":"/w/r"})", "/cache/argus", {}), "argus: status line busy");
}

TEST(StatusLine, SaysWhatItCouldNotRead) {
  test::FakeFiles files;
  test::FakeClock clock;
  EXPECT_EQ(run_status_line(files, clock, "", "/cache/argus", {}).substr(0, 7), "argus: ");
  // Without HOME there is no index and no log, and still a line.
  EXPECT_EQ(run_status_line(files, clock, R"({"cwd":"/w/r"})", "", {}), "r\nargus \xC2\xB7 no index yet \xC2\xB7 not serving this session \xC2\xB7 0 today");
}

}  // namespace
}  // namespace argus::mcp

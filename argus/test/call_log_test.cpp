//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/call_log.h"

#include <gtest/gtest.h>

#include <stdexcept>

#include "argus/mcp/usage.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::mcp {
namespace {

const std::string kCalls = "/cache/argus/calls";

CallEntry entry_of(std::string session, std::string root, std::string tool) {
  CallEntry e;
  e.wall = 1'798'502'400;
  e.session = std::move(session);
  e.via = "mcp";
  e.root = std::move(root);
  e.tool = std::move(tool);
  e.ms = 12;
  e.bytes = 345;
  e.arguments = Json::object({{"name", Json::string("Store")}});
  return e;
}

// Files that refuse every operation, as a full or read-only disk would.
class RefusingFiles final : public port::Files {
 public:
  port::FileInfo stat(const std::string&) override { throw std::runtime_error("no"); }
  std::optional<std::string> read(const std::string&, std::size_t) override { throw std::runtime_error("no"); }
  std::shared_ptr<const port::Mapped> map(const std::string&) override { throw std::runtime_error("no"); }
  std::vector<port::DirectoryEntry> list(const std::string&) override { throw std::runtime_error("no"); }
  std::optional<std::string> real_path(const std::string&) override { throw std::runtime_error("no"); }
  void write_atomic(const std::string&, std::string_view) override { throw std::runtime_error("no"); }
  void append(const std::string&, std::string_view) override { throw std::runtime_error("no"); }
  void make_directories(const std::string&) override { throw std::runtime_error("no"); }
  void remove(const std::string&) override { throw std::runtime_error("no"); }
  std::unique_ptr<port::FileLock> lock(const std::string&, std::chrono::milliseconds) override { throw std::runtime_error("no"); }
};

TEST(CallLog, DatesTheDay) {
  EXPECT_EQ(civil_date(0), "1970-01-01");
  EXPECT_EQ(civil_date(20'816), "2026-12-29");
  EXPECT_EQ(civil_date(20'818), "2026-12-31");
  EXPECT_EQ(civil_date(20'819), "2027-01-01");
  EXPECT_EQ(civil_date(11'016), "2000-02-29");
}

TEST(CallLog, ALineHoldsTheFieldsInOrder) {
  CallEntry e = entry_of("68ef04fa", "/w/r", "find");
  e.marks = mark_empty | mark_fallback;
  EXPECT_EQ(format_call(e), "1798502400\t68ef04fa\tmcp\t/w/r\tfind\t12\t345\t0\tempty,fallback\t{\"name\":\"Store\"}\n");
  e.session.clear();
  e.marks = 0;
  e.exit = 2;
  EXPECT_EQ(format_call(e), "1798502400\t-\tmcp\t/w/r\tfind\t12\t345\t2\t-\t{\"name\":\"Store\"}\n");
  e.marks = mark_name_only | mark_stale;
  EXPECT_NE(format_call(e).find("\tname-only,stale\t"), std::string::npos);
}

TEST(CallLog, NoFieldBreaksTheLine) {
  CallEntry e = entry_of("a\tb", "/w/odd\nroot", "fi\tnd");
  e.arguments = Json::object({{"pattern", Json::string("a\tb\nc")}});
  const std::string line = format_call(e);
  EXPECT_EQ(line.find('\n'), line.size() - 1);
  std::size_t tabs = 0;
  for (const char c : line) tabs += c == '\t';
  EXPECT_EQ(tabs, 9u);
  EXPECT_NE(line.find("\ta?b\t"), std::string::npos);
  EXPECT_NE(line.find("\t/w/odd?root\t"), std::string::npos);
}

TEST(CallLog, ArgumentsAreCutAndSoIsTheLine) {
  CallEntry e = entry_of("s", "/w/r", "grep");
  e.arguments = Json::object({{"pattern", Json::string(std::string(500, 'x'))}});
  const std::string line = format_call(e);
  EXPECT_NE(line.find("\"" + std::string(max_call_argument, 'x') + "\""), std::string::npos);
  EXPECT_EQ(line.find(std::string(max_call_argument + 1, 'x')), std::string::npos);
  // A cut never splits a character.
  e.arguments = Json::object({{"name", Json::string(std::string(199, 'a') + "\xC3\xA9")}});
  EXPECT_NE(format_call(e).find("\"" + std::string(199, 'a') + "\""), std::string::npos);
  // Many arguments: the line is cut, and still one line.
  std::vector<Json> words;
  for (int i = 0; i < 100; ++i) words.push_back(Json::string(std::string(150, 'w')));
  e.arguments = Json::array(std::move(words));
  const std::string long_line = format_call(e);
  EXPECT_LE(long_line.size(), max_call_line);
  EXPECT_EQ(long_line.back(), '\n');
  EXPECT_EQ(long_line.find('\n'), long_line.size() - 1);
}

TEST(CallLog, AParsedLineGivesItsSessionAndRoot) {
  std::string_view session;
  std::string_view root;
  const std::string line = format_call(entry_of("68ef", "/w/r", "find"));
  ASSERT_TRUE(parse_call(std::string_view(line).substr(0, line.size() - 1), session, root));
  EXPECT_EQ(session, "68ef");
  EXPECT_EQ(root, "/w/r");
  EXPECT_FALSE(parse_call(calls_header, session, root));
  EXPECT_FALSE(parse_call("", session, root));
  EXPECT_FALSE(parse_call("1\t2\t3", session, root));
}

TEST(CallLog, WritesEachDaysFileWithItsHeader) {
  test::FakeFiles files;
  test::FakeClock clock;
  CallLog log(files, clock, kCalls);
  log.record(entry_of("s1", "/w/r", "find"));
  log.record(entry_of("s2", "/w/r", "refs"));
  const std::string path = kCalls + "/2026-12-29.tsv";
  ASSERT_TRUE(files.has(path));
  EXPECT_EQ(files.bytes_of(path), std::string(calls_header) + "\n" + format_call(entry_of("s1", "/w/r", "find")) + format_call(entry_of("s2", "/w/r", "refs")));
  // The day is the local one.
  clock.set_utc_offset(-3'600);
  log.record(entry_of("s1", "/w/r", "find"));
  EXPECT_TRUE(files.has(kCalls + "/2026-12-28.tsv"));
}

TEST(CallLog, StopsAtTheCapUntilTheNextDay) {
  test::FakeFiles files;
  test::FakeClock clock;
  const std::string path = kCalls + "/2026-12-29.tsv";
  files.put(path, std::string(calls_header) + "\n" + std::string(max_calls_file, 'x'));
  CallLog log(files, clock, kCalls);
  log.record(entry_of("s1", "/w/r", "find"));
  EXPECT_EQ(files.bytes_of(path).size(), calls_header.size() + 1 + max_calls_file);
  clock.set_wall(clock.wall_seconds() + 86'400);
  log.record(entry_of("s1", "/w/r", "find"));
  EXPECT_TRUE(files.has(kCalls + "/2026-12-30.tsv"));
}

TEST(CallLog, ANewDayRemovesFilesMoreThanAWeekOld) {
  test::FakeFiles files;
  test::FakeClock clock;                          // 2026-12-29
  files.put(kCalls + "/2026-12-21.tsv", "old");   // eight days before
  files.put(kCalls + "/2026-12-22.tsv", "kept");  // seven days before
  files.put(kCalls + "/2026-12-28.tsv", "kept");
  files.put(kCalls + "/statusline-s1.lock", "");
  files.put(kCalls + "/notes", "not ours");
  CallLog log(files, clock, kCalls);
  log.record(entry_of("s1", "/w/r", "find"));
  EXPECT_FALSE(files.has(kCalls + "/2026-12-21.tsv"));
  EXPECT_TRUE(files.has(kCalls + "/2026-12-22.tsv"));
  EXPECT_TRUE(files.has(kCalls + "/2026-12-28.tsv"));
  EXPECT_TRUE(files.has(kCalls + "/statusline-s1.lock"));
  EXPECT_TRUE(files.has(kCalls + "/notes"));
  // Only the day's first writer prunes: a file the day already has means it was done.
  files.put(kCalls + "/2026-12-01.tsv", "old");
  log.record(entry_of("s1", "/w/r", "find"));
  EXPECT_TRUE(files.has(kCalls + "/2026-12-01.tsv"));
}

TEST(CallLog, AFailingDiskCostsOnlyTheLine) {
  RefusingFiles files;
  test::FakeClock clock;
  CallLog log(files, clock, kCalls);
  EXPECT_NO_THROW(log.record(entry_of("s1", "/w/r", "find")));
  const auto counts = count_calls(files, kCalls, "s1", "/w/r", local_day(clock.wall_seconds(), 0));
  EXPECT_EQ(counts.session, 0u);
  EXPECT_EQ(counts.today, 0u);
}

TEST(CallLog, CountsASessionsCallsAndTheProjectsDay) {
  test::FakeFiles files;
  test::FakeClock clock;
  CallLog log(files, clock, kCalls);
  log.record(entry_of("s1", "/w/r", "find"));
  auto cli = entry_of("s1", "/w/r/build/wt-row1", "refs");  // the same session, in a worktree, by the command line
  cli.via = "cli";
  log.record(cli);
  log.record(entry_of("s2", "/w/r", "grep"));
  log.record(entry_of("s3", "/w/rival", "map"));  // another project whose name begins the same
  log.record(entry_of("", "/w/r", "show"));
  files.append(kCalls + "/2026-12-29.tsv", "torn line without its fields\n");
  const std::int64_t day = local_day(clock.wall_seconds(), 0);
  const auto counts = count_calls(files, kCalls, "s1", "/w/r", day);
  EXPECT_EQ(counts.session, 2u);
  EXPECT_EQ(counts.today, 4u);
  EXPECT_EQ(count_calls(files, kCalls, "s9", "/w/r", day - 1).today, 0u);
}

}  // namespace
}  // namespace argus::mcp

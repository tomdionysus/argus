//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The design: "A running server upgrades itself".

#include "argus/mcp/upgrade.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <vector>

#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::mcp {
namespace {

const std::string kBinary = "/home/u/.local/bin/argus";
const std::string kRoot = "/work/tree";
const std::string kCache = "/home/u/.cache/argus";
const std::string kLock = kCache + "/upgrade.lock";
const std::string kState = R"({"protocolVersion":"2025-03-26"})";

// Holds posted tasks until the test runs them, as the server's own thread would later.
class HeldExecutor final : public port::Executor {
 public:
  void post(std::function<void()> task) override { held.push_back(std::move(task)); }
  void run_each(const std::function<void(std::size_t)>& task) override { task(0); }
  std::size_t width() const override { return 1; }
  void run_held() {
    auto tasks = std::move(held);
    held.clear();
    for (auto& t : tasks) t();
  }
  std::vector<std::function<void()>> held;
};

struct World {
  test::FakeFiles files;
  test::FakeProcess process;
  test::InlineExecutor inline_executor;
  test::CaptureLog log;

  World() { files.put(kBinary, "argus 1.0.0 binary"); }
  Upgrade make(port::Executor& background, const std::string& root = kRoot) {
    return Upgrade(files, process, background, port::Logger(log, "mcp"), kBinary, "1.0.0", root, kCache);
  }
  Upgrade make() { return make(inline_executor); }
  void install(const std::string& version) {
    files.put(kBinary, "argus " + version + " binary");
    process.answer(kBinary + " --version", "argus " + version + "\n");
    process.answer(kBinary + " index --background", "indexed\n");
  }
  std::vector<std::string> resumed() const { return {kBinary, "mcp", "--resume", kState}; }
};

TEST(Upgrade, AnUnchangedBinaryIsNotChecked) {
  World w;
  Upgrade upgrade = w.make();
  upgrade.after_answer(true, kState);
  upgrade.after_answer(true, kState);
  EXPECT_TRUE(w.process.calls.empty());
  EXPECT_TRUE(w.process.replaced.empty());
}

TEST(Upgrade, AChangedBinaryIsCheckedWarmedThenRunInPlaceWhenQuiet) {
  World w;
  Upgrade upgrade = w.make();
  w.install("1.0.1");
  upgrade.after_answer(false, kState);
  EXPECT_EQ(w.process.calls, (std::vector<std::string>{kRoot + ": " + kBinary + " --version", kRoot + ": " + kBinary + " index --background"}))
      << "the new binary is checked, then brings the session's store up to date at a lower priority";
  EXPECT_TRUE(w.process.replaced.empty()) << "input waits unread: not now";
  upgrade.after_answer(true, kState);
  ASSERT_EQ(w.process.replaced.size(), 1u);
  EXPECT_EQ(w.process.replaced[0], w.resumed());
}

TEST(Upgrade, TheCheckRunsOffTheServingThread) {
  World w;
  HeldExecutor background;
  Upgrade upgrade = w.make(background);
  w.install("1.0.1");
  upgrade.after_answer(true, kState);
  EXPECT_TRUE(w.process.calls.empty()) << "the serving thread starts the check and goes on";
  EXPECT_EQ(background.held.size(), 1u);
  upgrade.after_answer(true, kState);
  EXPECT_EQ(background.held.size(), 1u) << "one check at a time";
  EXPECT_TRUE(w.process.replaced.empty());
  background.run_held();
  upgrade.after_answer(true, kState);
  EXPECT_EQ(w.process.replaced.size(), 1u);
}

TEST(Upgrade, ABinaryThatFailsItsCheckIsKeptOffAndNotCheckedAgain) {
  World w;
  Upgrade upgrade = w.make();
  w.files.put(kBinary, "broken");
  w.process.answer(kBinary + " --version", "", 1, "dyld: missing symbol");
  upgrade.after_answer(true, kState);
  upgrade.after_answer(true, kState);
  EXPECT_EQ(w.process.calls, (std::vector<std::string>{kRoot + ": " + kBinary + " --version"})) << "checked once, and never indexed with";
  EXPECT_TRUE(w.process.replaced.empty());
  ASSERT_EQ(w.log.lines.size(), 1u);
  EXPECT_NE(w.log.lines[0].find("dyld: missing symbol"), std::string::npos) << w.log.lines[0];
  EXPECT_NE(w.log.lines[0].find("staying at 1.0.0"), std::string::npos) << w.log.lines[0];
  // When the file changes again it is checked again.
  w.install("1.0.2");
  upgrade.after_answer(true, kState);
  EXPECT_EQ(w.process.replaced.size(), 1u);
}

TEST(Upgrade, ACheckThatTimesOutOrSaysNothingUsableIsAFailure) {
  for (const port::ProcessResult& result : {port::ProcessResult{true, -1, true, false, "", ""}, port::ProcessResult{true, 0, false, false, "hello\n", ""},
                                            port::ProcessResult{true, 0, false, false, "argus \n", ""}, port::ProcessResult{false, -1, false, false, "", ""}}) {
    World w;
    Upgrade upgrade = w.make();
    w.files.put(kBinary, "other");
    w.process.answers[kBinary + " --version"] = result;
    upgrade.after_answer(true, kState);
    EXPECT_TRUE(w.process.replaced.empty()) << result.out;
    EXPECT_EQ(w.process.calls.size(), 1u) << result.out;
    EXPECT_EQ(w.log.lines.size(), 1u) << result.out;
  }
}

TEST(Upgrade, TheSameVersionIsNeverRunAgain) {
  World w;
  Upgrade upgrade = w.make();
  w.install("1.0.0");  // the same build copied in again
  upgrade.after_answer(true, kState);
  upgrade.after_answer(true, kState);
  EXPECT_TRUE(w.process.replaced.empty());
  EXPECT_EQ(w.process.calls.size(), 1u);
  EXPECT_TRUE(w.log.lines.empty()) << "nothing went wrong";
  // An older version is a rollback, and is followed.
  w.install("0.9.9");
  upgrade.after_answer(true, kState);
  EXPECT_EQ(w.process.replaced.size(), 1u);
}

TEST(Upgrade, AFailedIndexStillMovesTheSessionOn) {
  World w;
  Upgrade upgrade = w.make();
  w.install("1.0.1");
  w.process.answer(kBinary + " index --background", "", 1, "cannot lock the store");
  upgrade.after_answer(true, kState);
  EXPECT_EQ(w.process.replaced.size(), 1u) << "the new server indexes on its first call instead";
  ASSERT_FALSE(w.log.lines.empty());
  EXPECT_NE(w.log.lines[0].find("cannot lock the store"), std::string::npos) << w.log.lines[0];
}

TEST(Upgrade, AReplacementThatFailsIsLoggedAndNotTriedAgain) {
  World w;
  Upgrade upgrade = w.make();
  w.install("1.0.1");
  upgrade.after_answer(true, kState);
  ASSERT_EQ(w.process.replaced.size(), 1u);  // the fake returns, as a failed exec does
  upgrade.after_answer(true, kState);
  upgrade.after_answer(true, kState);
  EXPECT_EQ(w.process.replaced.size(), 1u);
  bool logged = false;
  for (const auto& line : w.log.lines) logged = logged || line.find("the fake replaces nothing") != std::string::npos;
  EXPECT_TRUE(logged);
}

TEST(Upgrade, ABinaryChangedAgainDuringTheCheckIsCheckedAgain) {
  World w;
  HeldExecutor background;
  Upgrade upgrade = w.make(background);
  w.install("1.0.1");
  upgrade.after_answer(true, kState);
  background.run_held();
  w.install("1.0.2");  // replaced again before the server was quiet
  upgrade.after_answer(true, kState);
  EXPECT_TRUE(w.process.replaced.empty()) << "what was checked is no longer what is there";
  background.run_held();
  upgrade.after_answer(true, kState);
  EXPECT_EQ(w.process.replaced.size(), 1u);
}

// A server resumed by the new binary starts from that binary's identity, so it never runs itself
// again; with no binary of its own to watch, it never upgrades.
TEST(Upgrade, AResumedServerDoesNotMoveAgain) {
  World w;
  w.install("1.0.1");
  Upgrade upgrade = w.make();  // constructed after the change, as the resumed process is
  upgrade.after_answer(true, kState);
  EXPECT_TRUE(w.process.calls.empty());
  Upgrade blind(w.files, w.process, w.inline_executor, port::Logger(w.log, "mcp"), "", "1.0.0", kRoot, kCache);
  w.install("1.0.3");
  blind.after_answer(true, kState);
  EXPECT_TRUE(w.process.calls.empty());
}

// An answer given while a newer binary is installed and has not yet taken over says so, and
// which versions; any other answer carries nothing (Dannan, Nightcap; Tom: "Only when it differs").
TEST(Upgrade, AnAnswerFromAnOutgoingBinarySaysSo) {
  World w;
  HeldExecutor background;
  Upgrade upgrade = w.make(background);
  EXPECT_EQ(upgrade.stale_note(), "") << "nothing installed";
  w.install("1.0.1");
  EXPECT_EQ(upgrade.stale_note(), "argus 1.0.0 answered; a newer binary is installed and takes over shortly\n") << "before it is noticed";
  upgrade.after_answer(false, kState);
  EXPECT_EQ(upgrade.stale_note(), "argus 1.0.0 answered; a newer binary is installed and takes over shortly\n") << "while it is checked";
  background.run_held();
  EXPECT_EQ(upgrade.stale_note(), "argus 1.0.0 answered; argus 1.0.1 is installed and takes over shortly\n") << "checked, waiting for quiet";
}

TEST(Upgrade, ABinaryThatFailedItsCheckMarksNoAnswer) {
  World w;
  Upgrade upgrade = w.make();
  w.files.put(kBinary, "broken");
  w.process.answer(kBinary + " --version", "", 1, "dyld: missing symbol");
  upgrade.after_answer(true, kState);
  EXPECT_EQ(upgrade.stale_note(), "") << "this server stays, so it is the current one";
}

TEST(Upgrade, AServerThatNeverUpgradesMarksNoAnswer) {
  World w;
  Upgrade upgrade(w.files, w.process, w.inline_executor, port::Logger(w.log, "mcp"), "", "1.0.0", kRoot, kCache);
  w.install("1.0.1");
  EXPECT_EQ(upgrade.stale_note(), "");
}

// The checks are bounded across servers (the LDC, 0.1.10: ten servers made 22 processes on one
// install): each runs its children under one lock in the cache directory, so however many
// servers see a new binary, at most one of their children runs at a time.
TEST(Upgrade, ServersCheckOneAtATime) {
  World w;
  HeldExecutor a_thread, b_thread, c_thread;
  Upgrade a = w.make(a_thread, "/work/a");
  Upgrade b = w.make(b_thread, "/work/b");
  Upgrade c = w.make(c_thread, "/work/c");
  w.install("1.0.1");
  a.after_answer(true, kState);
  b.after_answer(true, kState);
  c.after_answer(true, kState);
  std::size_t running = 0, most = 0;
  bool once = false;
  w.process.while_running = [&](const std::string&) {
    most = std::max(most, ++running);
    if (!once) {
      once = true;  // while a's first child runs, b and c check
      b_thread.run_held();
      c_thread.run_held();
    }
    --running;
  };
  a_thread.run_held();
  EXPECT_EQ(most, 1u);
  EXPECT_EQ(w.process.calls, (std::vector<std::string>{"/work/a: " + kBinary + " --version", "/work/a: " + kBinary + " index --background"}))
      << "b and c found the lock held and started nothing";
  // They try again after their next answer, one after the other.
  w.process.while_running = nullptr;
  b.after_answer(true, kState);
  c.after_answer(true, kState);
  b_thread.run_held();
  c_thread.run_held();
  a.after_answer(true, kState);
  b.after_answer(true, kState);
  c.after_answer(true, kState);
  EXPECT_EQ(w.process.replaced.size(), 3u) << "each moved on in the end";
}

// The version a binary prints is kept in the cache directory by the binary's identity, so only
// the first server to see it asks; each root is still indexed, by its own server.
TEST(Upgrade, TheVersionIsAskedOnceForAllServers) {
  World w;
  Upgrade a = w.make(w.inline_executor, "/work/a");
  Upgrade b = w.make(w.inline_executor, "/work/b");
  w.install("1.0.1");
  a.after_answer(false, kState);
  b.after_answer(false, kState);
  EXPECT_EQ(w.process.calls, (std::vector<std::string>{"/work/a: " + kBinary + " --version", "/work/a: " + kBinary + " index --background",
                                                       "/work/b: " + kBinary + " index --background"}));
  b.after_answer(true, kState);
  ASSERT_EQ(w.process.replaced.size(), 1u);
  // Another install changes the identity, and the version is asked again.
  w.install("1.0.2");
  Upgrade c = w.make(w.inline_executor, "/work/c");
  w.install("1.0.3");
  c.after_answer(false, kState);
  EXPECT_EQ(w.process.calls.back(), "/work/c: " + kBinary + " index --background");
  EXPECT_EQ(w.process.calls[w.process.calls.size() - 2], "/work/c: " + kBinary + " --version");
}

// A server that dies while it holds the lock holds it no longer (flock, never a lockfile's
// existence): the next server goes on.
TEST(Upgrade, AHolderThatDiesHoldsNothing) {
  World w;
  HeldExecutor background;
  Upgrade upgrade = w.make(background);
  w.install("1.0.1");
  auto holder = w.files.lock(kLock, std::chrono::milliseconds(0));
  ASSERT_NE(holder, nullptr);
  upgrade.after_answer(true, kState);
  background.run_held();
  EXPECT_TRUE(w.process.calls.empty()) << "another server holds the lock";
  EXPECT_TRUE(w.process.replaced.empty());
  holder.reset();  // it dies
  upgrade.after_answer(true, kState);
  background.run_held();
  EXPECT_EQ(w.process.calls.size(), 2u);
  upgrade.after_answer(true, kState);
  EXPECT_EQ(w.process.replaced.size(), 1u);
}

}  // namespace
}  // namespace argus::mcp

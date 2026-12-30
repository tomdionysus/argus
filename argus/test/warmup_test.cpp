//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/warmup.h"

#include <gtest/gtest.h>

#include <atomic>
#include <future>
#include <thread>

#include "argus/test/fakes/fakes.h"

namespace argus::mcp {
namespace {

Indexed indexed() { return Indexed{"/work", nullptr, ""}; }

TEST(Warmup, WithoutAStartupRefreshACallRefreshesAsBefore) {
  test::CaptureLog log;
  int calls = 0;
  Warmup warmup(
      [&calls](std::string&) -> std::optional<Indexed> {
        ++calls;
        return indexed();
      },
      port::Logger(log, "index"));
  std::string error;
  const auto answer = warmup.refresh(error);
  ASSERT_TRUE(answer) << error;
  EXPECT_EQ(answer->root, "/work");
  EXPECT_EQ(calls, 1);
}

TEST(Warmup, ACallWaitsForTheStartupRefreshThenCatchesUp) {
  test::CaptureLog log;
  std::promise<void> release;
  std::shared_future<void> released = release.get_future().share();
  std::atomic<int> running{0}, most{0}, calls{0};
  const Refresh refresh = [&](std::string&) -> std::optional<Indexed> {
    const int now = ++running;
    if (now > most) most = now;
    if (++calls == 1) released.wait();  // the startup refresh, held until the call has been made
    --running;
    return indexed();
  };
  Warmup warmup(refresh, port::Logger(log, "index"));

  warmup.begin();  // on the serving thread, before the startup thread exists
  std::thread startup([&] { warmup.run(refresh); });
  std::promise<bool> answered;
  std::thread call([&] {
    std::string error;
    answered.set_value(warmup.refresh(error).has_value());
  });
  auto answer = answered.get_future();
  EXPECT_EQ(answer.wait_for(std::chrono::milliseconds(50)), std::future_status::timeout) << "the call waits for the startup refresh";
  release.set_value();
  EXPECT_TRUE(answer.get());
  startup.join();
  call.join();
  EXPECT_EQ(calls, 2) << "the call still catches up after the startup refresh";
  EXPECT_EQ(most, 1) << "never two refreshes at once";
}

// The design: a server upgrades only once its startup refresh has finished.
TEST(Warmup, SaysWhileTheStartupRefreshRuns) {
  test::CaptureLog log;
  Warmup warmup([](std::string&) -> std::optional<Indexed> { return indexed(); }, port::Logger(log, "index"));
  EXPECT_FALSE(warmup.running());
  warmup.begin();
  EXPECT_TRUE(warmup.running());
  warmup.run([&](std::string&) -> std::optional<Indexed> {
    EXPECT_TRUE(warmup.running());
    return indexed();
  });
  EXPECT_FALSE(warmup.running());
}

TEST(Warmup, AStartupFailureIsLoggedAndTheCallReportsItAgain) {
  test::CaptureLog log;
  const Refresh refresh = [](std::string& error) -> std::optional<Indexed> {
    error = "HOME is not set, so there is nowhere to keep the index";
    return std::nullopt;
  };
  Warmup warmup(refresh, port::Logger(log, "index"));
  warmup.begin();
  warmup.run(refresh);
  ASSERT_EQ(log.lines.size(), 1u);
  EXPECT_NE(log.lines[0].find("HOME is not set"), std::string::npos) << log.lines[0];
  std::string error;
  EXPECT_FALSE(warmup.refresh(error));
  EXPECT_NE(error.find("HOME is not set"), std::string::npos) << error;
}

TEST(Warmup, AThrownRefreshAtStartIsLoggedAndReleasesTheCall) {
  test::CaptureLog log;
  int calls = 0;
  const Refresh refresh = [&calls](std::string&) -> std::optional<Indexed> {
    if (++calls == 1) throw std::runtime_error("disk gone");
    return indexed();
  };
  Warmup warmup(refresh, port::Logger(log, "index"));
  warmup.begin();
  warmup.run(refresh);
  ASSERT_EQ(log.lines.size(), 1u);
  EXPECT_NE(log.lines[0].find("disk gone"), std::string::npos) << log.lines[0];
  std::string error;
  EXPECT_TRUE(warmup.refresh(error)) << error;
}

}  // namespace
}  // namespace argus::mcp

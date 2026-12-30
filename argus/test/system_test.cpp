//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The real adapters, against the real file system under the build tree and real programs.

#include <gtest/gtest.h>
#include <unistd.h>

#include <atomic>
#include <filesystem>

#include "argus/system/system_files.h"
#include "argus/system/system_process.h"
#include "argus/system/system_runtime.h"

namespace argus::system {
namespace {

namespace fs = std::filesystem;

class SystemFilesTest : public ::testing::Test {
 protected:
  void SetUp() override {
    _root = (fs::temp_directory_path() / ("argus-test-" + std::to_string(::getpid()))).string();
    fs::remove_all(_root);
    fs::create_directories(_root);
  }
  void TearDown() override { fs::remove_all(_root); }

  std::string _root;
  SystemFiles _files;
};

TEST_F(SystemFilesTest, WriteReadMapListRemove) {
  _files.make_directories(_root + "/a/b");
  _files.write_atomic(_root + "/a/b/f.txt", "hello\n");
  EXPECT_EQ(_files.read(_root + "/a/b/f.txt", 100).value(), "hello\n");
  EXPECT_EQ(_files.read(_root + "/a/b/f.txt", 2).value(), "he");
  EXPECT_FALSE(_files.read(_root + "/nothing", 100).has_value());
  const auto info = _files.stat(_root + "/a/b/f.txt");
  EXPECT_TRUE(info.regular);
  EXPECT_EQ(info.size, 6u);
  EXPECT_GT(info.mtime_ns, 0);
  const auto mapped = _files.map(_root + "/a/b/f.txt");
  ASSERT_NE(mapped, nullptr);
  EXPECT_EQ(mapped->bytes(), "hello\n");
  const auto entries = _files.list(_root + "/a");
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_TRUE(entries[0].directory);
  // No temporaries are left behind.
  EXPECT_EQ(_files.list(_root + "/a/b").size(), 1u);
  _files.remove(_root + "/a");
  EXPECT_FALSE(_files.stat(_root + "/a").exists);
  _files.remove(_root + "/a");  // missing is not an error
}

TEST_F(SystemFilesTest, AppendCreatesPrivatelyAndAddsToTheEnd) {
  const std::string path = _root + "/log";
  _files.append(path, "one\n");
  _files.append(path, "two\n");
  EXPECT_EQ(_files.read(path, 100).value(), "one\ntwo\n");
  EXPECT_EQ(fs::status(path).permissions() & fs::perms::all, fs::perms::owner_read | fs::perms::owner_write);
  EXPECT_THROW(_files.append(_root + "/no/such/dir/log", "x"), std::runtime_error);
}

// The design: the status line's whole run, reading stdin included, has a deadline of a second. Its
// stdin here never closes; HOME is the temporary root, so the real cache is never touched.
TEST_F(SystemFilesTest, TheStatusLineEndsAtItsDeadline) {
  SystemProcess process;
  const auto result = process.run(
      {"sh", "-c", "mkfifo \"$1/in\" && { sleep 4 > \"$1/in\" 2>/dev/null & } && HOME=\"$1\" exec \"$2\" statusline < \"$1/in\"", "sh", _root, ARGUS_BINARY},
      _root, std::chrono::milliseconds(2500), 1000);
  EXPECT_TRUE(result.started);
  EXPECT_FALSE(result.timed_out);
  EXPECT_EQ(result.status, 0);
  EXPECT_EQ(result.out, "argus: status line timed out");
}

TEST_F(SystemFilesTest, LockIsExclusiveAcrossHolders) {
  const std::string path = _root + "/lock";
  auto first = _files.lock(path, std::chrono::milliseconds(0));
  ASSERT_NE(first, nullptr);
  EXPECT_EQ(_files.lock(path, std::chrono::milliseconds(20)), nullptr);
  first.reset();
  EXPECT_NE(_files.lock(path, std::chrono::milliseconds(0)), nullptr);
}

TEST_F(SystemFilesTest, RealPathResolvesLinks) {
  _files.make_directories(_root + "/real/sub");
  fs::create_directory_symlink(_root + "/real", _root + "/link");
  const std::string real = fs::canonical(_root + "/real/sub").string();
  EXPECT_EQ(_files.real_path(_root + "/link/sub").value(), real);
  EXPECT_EQ(_files.real_path(_root + "/link/sub/../sub/").value(), real);
  EXPECT_FALSE(_files.real_path(_root + "/link/none").has_value());
}

TEST(SystemProcess, RunsAndCollectsOutput) {
  SystemProcess process;
  const auto result = process.run({"printf", "a\\nb"}, "/", std::chrono::seconds(5), 1000);
  EXPECT_TRUE(result.started);
  EXPECT_EQ(result.status, 0);
  EXPECT_EQ(result.out, "a\nb");
  const auto failed = process.run({"false"}, "/", std::chrono::seconds(5), 1000);
  EXPECT_EQ(failed.status, 1);
  // macOS refuses the spawn; glibc may start a child that exits 127.
  const auto missing = process.run({"argus-no-such-program"}, "/", std::chrono::seconds(5), 1000);
  EXPECT_TRUE(!missing.started || missing.status == 127);
  const auto where = process.run({"pwd"}, "/usr", std::chrono::seconds(5), 1000);
  EXPECT_EQ(where.out, "/usr\n");
  const auto big = process.run({"yes"}, "/", std::chrono::seconds(5), 100);
  EXPECT_TRUE(big.truncated);
  EXPECT_EQ(big.out.size(), 100u);
  const auto slow = process.run({"sleep", "5"}, "/", std::chrono::milliseconds(50), 100);
  EXPECT_TRUE(slow.timed_out);
}

// stderr is kept apart, so what git prints there never reaches what is parsed, and bounded.
TEST(SystemProcess, KeepsTheErrorOutputApart) {
  SystemProcess process;
  const auto both = process.run({"sh", "-c", "printf out; printf err >&2; exit 3"}, "/", std::chrono::seconds(5), 1000);
  EXPECT_EQ(both.status, 3);
  EXPECT_EQ(both.out, "out");
  EXPECT_EQ(both.err, "err");
  const auto loud = process.run({"sh", "-c", "head -c 100000 /dev/zero >&2; printf done"}, "/", std::chrono::seconds(5), 1000);
  EXPECT_EQ(loud.status, 0) << "a child that writes much to stderr is drained, not blocked";
  EXPECT_EQ(loud.out, "done");
  EXPECT_EQ(loud.err.size(), port::kMaxErrorOutput);
}

TEST(ThreadPool, RunsEveryTaskAndStops) {
  std::atomic<int> done{0};
  {
    ThreadPool pool(3, 4);
    EXPECT_EQ(pool.width(), 3u);
    for (int i = 0; i < 50; ++i) pool.post([&] { done.fetch_add(1); });
    pool.stop();
  }
  EXPECT_EQ(done.load(), 50);
}

// Every worker runs the task at once, each with its own index, and the call returns when all
// have finished.
TEST(ThreadPool, RunsEachWorkerAtOnceAndWaits) {
  SystemClock clock;
  ThreadPool pool(3, 4);
  std::atomic<int> arrived{0};
  std::atomic<int> finished{0};
  std::atomic<unsigned> seen{0};
  bool together = true;
  core::Mutex mutex;
  pool.run_each([&](std::size_t worker) {
    seen.fetch_or(1u << worker);
    arrived.fetch_add(1);
    const auto give_up = clock.steady() + std::chrono::seconds(10);
    while (arrived.load() < 3 && clock.steady() < give_up) {
    }
    if (arrived.load() < 3) {
      core::Lock lock(mutex);
      together = false;
    }
    finished.fetch_add(1);
  });
  EXPECT_EQ(finished.load(), 3);
  EXPECT_EQ(seen.load(), 7u);
  EXPECT_TRUE(together);
  pool.run_each([&](std::size_t) { finished.fetch_add(1); });  // and again
  EXPECT_EQ(finished.load(), 6);
}

// The setup verb registers this path, so it must be the binary itself, absolute and resolved.
TEST(SystemRuntime, KnowsItsOwnBinary) {
  SystemEnvironment environment;
  const auto path = environment.executable();
  ASSERT_TRUE(path);
  EXPECT_EQ(path->front(), '/');
  EXPECT_NE(path->find("argus_tests"), std::string::npos) << *path;
  EXPECT_TRUE(std::filesystem::is_regular_file(*path));
  EXPECT_EQ(std::filesystem::canonical(*path).string(), *path);
}

TEST(SystemRuntime, ClockAndEnvironment) {
  SystemClock clock;
  const auto a = clock.steady();
  EXPECT_LE(a, clock.steady());
  EXPECT_GT(clock.wall_seconds(), 1'700'000'000);
  SystemEnvironment environment;
  EXPECT_TRUE(environment.variable("PATH").has_value());
  EXPECT_FALSE(environment.variable("ARGUS_TEST_SURELY_UNSET").has_value());
  EXPECT_FALSE(environment.current_directory().empty());
}

}  // namespace
}  // namespace argus::system

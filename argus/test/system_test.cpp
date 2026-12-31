//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The real adapters, against the real file system under the build tree and real programs.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <sstream>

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

// grep on the command line takes `--path` as find and refs do (Dannan, Forest Quest), and `-n`,
// grep's habit, as nothing: its lines are always numbered (Ilmarinen).
TEST_F(SystemFilesTest, GrepTakesPathAndN) {
  fs::create_directories(_root + "/tree/a");
  fs::create_directories(_root + "/tree/b");
  _files.write_atomic(_root + "/tree/a/one.txt", "needle\n");
  _files.write_atomic(_root + "/tree/b/two.txt", "needle\n");
  SystemProcess process;
  const auto result = process.run({"sh", "-c", "cd \"$1/tree\" && git init -q && HOME=\"$1\" exec \"$2\" grep -n needle --path b", "sh", _root, ARGUS_BINARY},
                                  _root, std::chrono::milliseconds(20000), 4096);
  EXPECT_TRUE(result.started);
  EXPECT_EQ(result.status, 0) << result.out;
  EXPECT_NE(result.out.find("b/two.txt"), std::string::npos) << result.out;
  EXPECT_EQ(result.out.find("a/one.txt"), std::string::npos) << result.out;
}

// grep on the command line takes the options as the MCP tool names them, `--literal` and
// `--context` (Ilmarinen, Dagda), and grep's `-A` and `-B` (Forest Quest), each on its own side
// as grep reads them (Dagda).
TEST_F(SystemFilesTest, GrepTakesTheToolsNamesAndAB) {
  fs::create_directories(_root + "/tree");
  _files.write_atomic(_root + "/tree/a.txt", "one\ntwo\ninfo(x)\nfour\nfive\n");
  SystemProcess process;
  const auto run = [&](const std::string& args) {
    return process.run({"sh", "-c", "cd \"$1/tree\" && git init -q && HOME=\"$1\" exec \"$2\" grep " + args, "sh", _root, ARGUS_BINARY}, _root,
                       std::chrono::milliseconds(20000), 4096);
  };
  const auto literal = run("--literal 'info('");
  EXPECT_EQ(literal.status, 0) << literal.err;
  EXPECT_EQ(literal.out, run("-F 'info('").out);
  const auto context = run("--context 1 four");
  EXPECT_EQ(context.status, 0) << context.err;
  EXPECT_EQ(context.out, run("-C 1 four").out);
  const auto after = run("-A 1 four");
  EXPECT_EQ(after.status, 0) << after.err;
  EXPECT_NE(after.out.find("4: four"), std::string::npos) << after.out;
  EXPECT_NE(after.out.find("5- five"), std::string::npos) << after.out;
  EXPECT_EQ(after.out.find("3- info(x)"), std::string::npos) << after.out;
  const auto before = run("-B1 four");
  EXPECT_NE(before.out.find("3- info(x)"), std::string::npos) << before.out;
  EXPECT_EQ(before.out.find("5- five"), std::string::npos) << before.out;
  EXPECT_EQ(run("-A 1 -B 1 four").out, context.out) << "both sides";
  EXPECT_EQ(run("-C 2 -A 0 four").out, run("-B 2 four").out) << "-A overrides -C on its side";
  EXPECT_EQ(run("--context x four").status, 2);
}

// refs on the command line takes the kind as the MCP tool names it, `--kind callers`, as well as
// the leading word (Tenkai); one kind, given once.
TEST_F(SystemFilesTest, RefsTakesKindAsTheToolNamesIt) {
  fs::create_directories(_root + "/tree");
  _files.write_atomic(_root + "/tree/a.cpp", "int alpha() { return 1; }\nint beta() { return alpha(); }\nint (*p)() = alpha;\n");
  SystemProcess process;
  const auto run = [&](const std::string& args) {
    return process.run({"sh", "-c", "cd \"$1/tree\" && git init -q && HOME=\"$1\" exec \"$2\" refs " + args, "sh", _root, ARGUS_BINARY}, _root,
                       std::chrono::milliseconds(20000), 4096);
  };
  const auto word = run("callers alpha");
  const auto option = run("--kind callers alpha");
  EXPECT_EQ(option.status, 0) << option.err;
  EXPECT_EQ(option.out, word.out);
  EXPECT_NE(option.out.find("1 call"), std::string::npos) << option.out;
  EXPECT_EQ(run("--kind uses alpha").out, run("alpha").out);
  EXPECT_EQ(run("--kind friends alpha").status, 2);
  EXPECT_EQ(run("--kind callers callees alpha").status, 2) << "one kind";
}

// The design ("A running server upgrades itself"): the built binary, serving a session over a
// pipe, finds a new binary renamed over its own, checks it, and runs it in place: the same process
// id, every request answered once and in order, no descriptor carried across, and the store's lock
// taken cleanly by the new process. The new binary is a script that says it is 9.9.9 and runs the
// built one, so the resumed server watches the built binary and moves no further.
// A server's input may be a named pipe. macOS's poll says nothing of one whose writer has gone, so
// a server waiting on it with poll never saw its end and never exited (found by
// ARunningServerUpgradesInPlace).
TEST_F(SystemFilesTest, TheStdioStreamSeesTheEndOfANamedPipe) {
  const std::string fifo = _root + "/in";
  ASSERT_EQ(::mkfifo(fifo.c_str(), 0600), 0);
  const int in = ::open(fifo.c_str(), O_RDONLY | O_NONBLOCK);
  ASSERT_GE(in, 0);
  const int writer = ::open(fifo.c_str(), O_WRONLY);
  ASSERT_GE(writer, 0);
  ASSERT_EQ(::fcntl(in, F_SETFL, 0), 0);
  StdioStream stream(in, writer);
  ASSERT_EQ(::write(writer, "one\n", 4), 4);
  ::close(writer);
  EXPECT_TRUE(stream.input_within(std::chrono::milliseconds(1000)));
  std::string line;
  ASSERT_EQ(stream.read_line(100, line), port::Stream::Read::line);
  EXPECT_TRUE(stream.input_within(std::chrono::milliseconds(1000))) << "the end is there to read";
  EXPECT_EQ(stream.read_line(100, line), port::Stream::Read::end);
  ::close(in);
}

TEST_F(SystemFilesTest, ARunningServerUpgradesInPlace) {
  const std::string binary = ARGUS_BINARY;
  fs::create_directories(_root + "/bin");
  fs::create_directories(_root + "/home");
  fs::create_directories(_root + "/tree");
  fs::copy_file(binary, _root + "/bin/argus");
  fs::permissions(_root + "/bin/argus", fs::perms::owner_all);
  std::ofstream(_root + "/tree/a.cpp") << "int alpha() { return 1; }\n";
  std::ofstream(_root + "/wrapper") << "#!/bin/sh\nif [ \"$1\" = --version ]; then echo 'argus 9.9.9'; exit 0; fi\nexec '" << binary << "' \"$@\"\n";
  fs::permissions(_root + "/wrapper", fs::perms::owner_all);
  const auto call = [](int id) {
    return "{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) +
           ",\"method\":\"tools/call\",\"params\":{\"name\":\"find\",\"arguments\":{\"name\":\"alpha\"}}}";
  };
  const std::string init =
      R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","capabilities":{},"clientInfo":{"name":"t"}}})";
  std::ofstream(_root + "/driver.sh") << "set -e\n"
                                         "T=\"$1\"\n"
                                         "cd \"$T/tree\" && git init -q .\n"
                                         "mkfifo \"$T/in\"\n"
                                         "HOME=\"$T/home\" \"$T/bin/argus\" mcp < \"$T/in\" > \"$T/out\" 2> \"$T/err\" &\n"
                                         "pid=$!\n"
                                         "exec 3> \"$T/in\"\n"
                                         "fds() { if [ -d /proc/$pid/fd ]; then ls /proc/$pid/fd; else lsof -a -p $pid -Ff 2>/dev/null | sed -n "
                                         "'s/^f\\([0-9][0-9]*\\)$/\\1/p'; fi | awk '$1 > 2' | wc -l; }\n"
                                         "printf '%s\\n' '"
                                      << init << "' '" << call(2)
                                      << "' >&3\n"
                                         "sleep 2\n"
                                         "echo \"before $(fds | tr -d ' ')\" > \"$T/report\"\n"
                                         "cp \"$T/wrapper\" \"$T/bin/.argus.new\" && mv \"$T/bin/.argus.new\" \"$T/bin/argus\"\n"
                                         "sleep 5\n"
                                         "echo \"quiet $(ps -o command= -p $pid)\" >> \"$T/report\"\n"
                                         "printf '%s\\n' '"
                                      << call(3)
                                      << "' >&3\n"
                                         "sleep 3\n"
                                         "printf '%s\\n' '"
                                      << call(4)
                                      << "' >&3\n"
                                         "sleep 2\n"
                                         "echo \"command $(ps -o command= -p $pid)\" >> \"$T/report\"\n"
                                         "echo \"after $(fds | tr -d ' ')\" >> \"$T/report\"\n"
                                         "printf '%s\\n' '"
                                      << call(5)
                                      << "' >&3\n"
                                         "sleep 1\n"
                                         "exec 3>&-\n"
                                         "wait $pid\n"
                                         "echo \"status $?\" >> \"$T/report\"\n";
  SystemProcess process;
  const auto result = process.run({"sh", _root + "/driver.sh", _root}, _root, std::chrono::seconds(30), 4096);
  ASSERT_TRUE(result.started);
  ASSERT_FALSE(result.timed_out);
  ASSERT_EQ(result.status, 0) << result.err;
  const auto slurp = [](const std::string& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
  };
  const std::string out = slurp(_root + "/out");
  const std::string report = slurp(_root + "/report");
  const std::string err = slurp(_root + "/err");
  std::vector<std::string> lines;
  std::stringstream split(out);
  for (std::string line; std::getline(split, line);) lines.push_back(line);
  ASSERT_EQ(lines.size(), 5u) << out << err;
  for (int id = 1; id <= 5; ++id) {
    EXPECT_NE(lines[id - 1].find("\"id\":" + std::to_string(id) + ","), std::string::npos) << lines[id - 1];
    if (id > 1) {
      EXPECT_NE(lines[id - 1].find("alpha"), std::string::npos) << lines[id - 1];
      EXPECT_NE(lines[id - 1].find("\"isError\":false"), std::string::npos) << lines[id - 1];
    }
  }
  EXPECT_NE(report.find("quiet " + binary + " mcp --resume {"), std::string::npos) << "moved at the first quiet moment, with no call: " << report << err;
  EXPECT_NE(report.find("command " + binary + " mcp --resume {"), std::string::npos) << report << err;
  EXPECT_NE(report.find("status 0"), std::string::npos) << report;
  int before = -1, after = -1;
  std::sscanf(report.c_str(), "before %d", &before);
  if (const auto at = report.find("after "); at != std::string::npos) std::sscanf(report.c_str() + at, "after %d", &after);
  EXPECT_GE(before, 0) << report;
  EXPECT_LE(after, before) << "the resumed server holds no descriptor it did not open: " << report;
  EXPECT_NE(err.find("moving to argus 9.9.9"), std::string::npos) << err;
  EXPECT_EQ(err.find("argus error"), std::string::npos) << err;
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

// The design: a child that passes its deadline is killed and reaped, leaving no process behind.
TEST_F(SystemFilesTest, AChildPastItsDeadlineLeavesNothing) {
  SystemProcess process;
  const auto result = process.run({"sh", "-c", "echo $$ > \"$1/pid\"; exec sleep 5", "sh", _root}, _root, std::chrono::milliseconds(300), 100);
  EXPECT_TRUE(result.timed_out);
  const auto pid = std::stol(_files.read(_root + "/pid", 100).value_or("0"));
  ASSERT_GT(pid, 0);
  EXPECT_EQ(::kill(static_cast<pid_t>(pid), 0), -1) << "no child and no zombie";
  EXPECT_EQ(errno, ESRCH);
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

// The wait for input has a deadline, so the serving thread can act between messages; input in the
// pipe, in the stream's buffer, or the end of the stream each end it at once.
TEST(SystemRuntime, TheStdioStreamWaitsForInputUntilADeadline) {
  int in[2];
  int out[2];
  ASSERT_EQ(::pipe(in), 0);
  ASSERT_EQ(::pipe(out), 0);
  StdioStream stream(in[0], out[1]);
  EXPECT_FALSE(stream.input_within(std::chrono::milliseconds(20)));
  ASSERT_EQ(::write(in[1], "one\ntwo\n", 8), 8);
  EXPECT_TRUE(stream.input_within(std::chrono::milliseconds(0)));
  std::string line;
  ASSERT_EQ(stream.read_line(100, line), port::Stream::Read::line);
  EXPECT_TRUE(stream.input_within(std::chrono::milliseconds(0))) << "the second line is in the buffer";
  ASSERT_EQ(stream.read_line(100, line), port::Stream::Read::line);
  EXPECT_FALSE(stream.input_within(std::chrono::milliseconds(0)));
  ::close(in[1]);
  EXPECT_TRUE(stream.input_within(std::chrono::milliseconds(1000))) << "the end is there to read";
  EXPECT_EQ(stream.read_line(100, line), port::Stream::Read::end);
  ::close(in[0]);
  ::close(out[0]);
  ::close(out[1]);
}

// The design: the server moves to a new binary only when no input waits in its own buffer.
TEST(SystemRuntime, TheStdioStreamSaysWhenInputWaits) {
  int in[2];
  int out[2];
  ASSERT_EQ(::pipe(in), 0);
  ASSERT_EQ(::pipe(out), 0);
  StdioStream stream(in[0], out[1]);
  EXPECT_FALSE(stream.waiting());
  ASSERT_EQ(::write(in[1], "one\ntwo\n", 8), 8);
  std::string line;
  ASSERT_EQ(stream.read_line(100, line), port::Stream::Read::line);
  EXPECT_EQ(line, "one");
  EXPECT_TRUE(stream.waiting()) << "the second line was read with the first";
  ASSERT_EQ(stream.read_line(100, line), port::Stream::Read::line);
  EXPECT_EQ(line, "two");
  EXPECT_FALSE(stream.waiting());
  ASSERT_EQ(::write(in[1],
                    "three\r\n"
                    "four",
                    11),
            11);
  ::close(in[1]);
  ASSERT_EQ(stream.read_line(100, line), port::Stream::Read::line);
  EXPECT_EQ(line, "three");
  ASSERT_EQ(stream.read_line(3, line), port::Stream::Read::too_long);
  EXPECT_EQ(stream.read_line(100, line), port::Stream::Read::end);
  EXPECT_TRUE(stream.write("answer\n"));
  char got[16] = {};
  EXPECT_EQ(::read(out[0], got, sizeof got), 7);
  EXPECT_STREQ(got, "answer\n");
  ::close(in[0]);
  ::close(out[0]);
  ::close(out[1]);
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

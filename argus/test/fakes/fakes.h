//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The small fakes: a clock the test moves, an environment the test fills, a process runner
// that answers from a script, an executor that runs each task inline, a log that keeps its
// lines, a watcher the test fires and a stream that reads what the test wrote to it.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "argus/core/thread_safety.h"
#include "argus/port/clock.h"
#include "argus/port/environment.h"
#include "argus/port/executor.h"
#include "argus/port/log.h"
#include "argus/port/process.h"
#include "argus/port/stream.h"
#include "argus/port/watcher.h"

namespace argus::test {

class FakeClock final : public port::Clock {
 public:
  std::chrono::nanoseconds steady() const override { return _steady; }
  std::int64_t wall_seconds() const override { return _wall; }
  std::int64_t utc_offset(std::int64_t) const override { return _offset; }
  void advance(std::chrono::nanoseconds by) { _steady += by; }
  void set_wall(std::int64_t seconds) { _wall = seconds; }
  void set_utc_offset(std::int64_t seconds) { _offset = seconds; }

 private:
  std::chrono::nanoseconds _steady{1'000'000'000};
  std::int64_t _wall = 1'798'502'400;  // 2026-12-29T00:00:00Z
  std::int64_t _offset = 0;
};

class FakeEnvironment final : public port::Environment {
 public:
  std::optional<std::string> variable(const std::string& name) const override {
    const auto it = values.find(name);
    if (it == values.end()) return std::nullopt;
    return it->second;
  }
  std::string current_directory() const override { return directory; }
  std::int64_t process_id() const override { return self; }
  std::vector<std::int64_t> ancestors(std::size_t depth) const override {
    return {parents.begin(), parents.begin() + static_cast<std::ptrdiff_t>(std::min(depth, parents.size()))};
  }
  std::optional<std::string> executable() const override { return program; }

  std::map<std::string, std::string> values;
  std::string directory = "/work";
  std::optional<std::string> program = "/opt/argus/bin/argus";
  std::int64_t self = 200;
  std::vector<std::int64_t> parents{100, 1};
};

// Answers each run with the result scripted for its joined argv, or "not started".
class FakeProcess final : public port::Process {
 public:
  port::ProcessResult run(const std::vector<std::string>& argv, const std::string& directory, std::chrono::milliseconds, std::size_t) override {
    std::string key;
    for (const auto& a : argv) key += (key.empty() ? "" : " ") + a;
    {
      core::Lock lock(_mutex);
      calls.push_back(directory + ": " + key);
    }
    if (while_running) while_running(key);
    core::Lock lock(_mutex);
    const auto it = answers.find(key);
    if (it == answers.end()) return {};
    return it->second;
  }
  std::string replace(const std::vector<std::string>& argv) override {
    core::Lock lock(_mutex);
    replaced.push_back(argv);
    return "the fake replaces nothing";
  }
  void answer(const std::string& command, std::string out, int status = 0, std::string err = {}) {
    core::Lock lock(_mutex);
    answers[command] = port::ProcessResult{true, status, false, false, std::move(out), std::move(err)};
  }

  // Called with the command line while the child "runs", outside the fake's lock, so that a test
  // can do what other processes would meanwhile. Set it before the fake is shared between threads.
  std::function<void(const std::string& command)> while_running;
  std::map<std::string, port::ProcessResult> answers;
  std::vector<std::string> calls;
  std::vector<std::vector<std::string>> replaced;

 private:
  core::Mutex _mutex;
};

// Runs each task inline, and run_each's workers one after another.
class InlineExecutor final : public port::Executor {
 public:
  explicit InlineExecutor(std::size_t width = 1) : _width(width) {}
  void post(std::function<void()> task) override { task(); }
  void run_each(const std::function<void(std::size_t)>& task) override {
    for (std::size_t w = 0; w < _width; ++w) task(w);
  }
  std::size_t width() const override { return _width; }

 private:
  std::size_t _width;
};

class CaptureLog final : public port::LogSink {
 public:
  void write(port::Level, std::string_view scope, std::string_view message) override {
    core::Lock lock(_mutex);
    lines.push_back(std::string(scope) + ": " + std::string(message));
  }
  std::vector<std::string> lines;

 private:
  core::Mutex _mutex;
};

class FakeWatcher final : public port::Watcher {
 public:
  std::uint64_t watch(const std::string& root, Callback on_change) override {
    if (!available) return 0;
    _watches[++_next] = {root, std::move(on_change)};
    return _next;
  }
  void unwatch(std::uint64_t id) override { _watches.erase(id); }
  // Delivers a change to every watch whose root holds the path.
  void fire(const std::vector<std::string>& paths) {
    for (auto& [id, watch] : _watches) watch.second(paths);
  }
  std::size_t active() const { return _watches.size(); }

  bool available = true;

 private:
  std::map<std::uint64_t, std::pair<std::string, Callback>> _watches;
  std::uint64_t _next = 0;
};

// Reads `input` as the client's messages and keeps what is written; `gone` makes writes fail.
class FakeStream final : public port::Stream {
 public:
  explicit FakeStream(std::string text = {}) : input(std::move(text)) {}
  Read read_line(std::size_t max, std::string& line) override {
    line.clear();
    ++_reads;
    if (_at >= input.size()) return Read::end;
    const std::size_t end = input.find('\n', _at);
    const std::size_t stop = end == std::string::npos ? input.size() : end;
    line = input.substr(_at, stop - _at);
    _at = end == std::string::npos ? input.size() : end + 1;
    if (line.size() > max) {
      line.clear();
      return Read::too_long;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return Read::line;
  }
  bool write(std::string_view text) override {
    if (gone) return false;
    output += text;
    return true;
  }
  // Input not yet come (a silence before it) does not wait.
  bool waiting() const override { return _at < input.size() && !silent(); }
  // Before the n'th read, `silences[n]` waits end with nothing come (none past the list's end).
  bool input_within(std::chrono::milliseconds) override {
    if (waiting()) ++waited_on_buffered;
    if (silent()) {
      --silences[_reads];
      return false;
    }
    return true;
  }

  std::string input;
  std::string output;
  bool gone = false;
  std::vector<std::size_t> silences;
  std::size_t waited_on_buffered = 0;  // waits asked for while input was already in the buffer

 private:
  std::size_t _at = 0;
  std::size_t _reads = 0;
  bool silent() const { return _reads < silences.size() && silences[_reads] > 0; }
};

}  // namespace argus::test

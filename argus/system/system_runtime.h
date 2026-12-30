//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The small adapters: the system clock, the process environment, stderr logging, stdin and
// stdout as the MCP stream, and the pool of worker threads.

#include <cstdio>
#include <deque>
#include <functional>
#include <thread>
#include <vector>

#include "argus/core/thread_safety.h"
#include "argus/port/clock.h"
#include "argus/port/environment.h"
#include "argus/port/executor.h"
#include "argus/port/log.h"
#include "argus/port/stream.h"

namespace argus::system {

class SystemClock final : public port::Clock {
 public:
  std::chrono::nanoseconds steady() const override;
  std::int64_t wall_seconds() const override;
  std::int64_t utc_offset(std::int64_t wall_seconds) const override;
};

class SystemEnvironment final : public port::Environment {
 public:
  std::optional<std::string> variable(const std::string& name) const override;
  std::string current_directory() const override;
  std::int64_t process_id() const override;
  std::vector<std::int64_t> ancestors(std::size_t depth) const override;
  std::optional<std::string> executable() const override;
};

class StderrLog final : public port::LogSink {
 public:
  explicit StderrLog(port::Level minimum) : _minimum(minimum) {}
  void write(port::Level level, std::string_view scope, std::string_view message) override;

 private:
  port::Level _minimum;
  core::Mutex _mutex;
};

// A client on two descriptors: the process's stdin and stdout when it serves, and nothing else may
// write to that stdout. Input is read into the stream's own buffer, so it can say what waits.
class StdioStream final : public port::Stream {
 public:
  StdioStream(int in, int out) : _in(in), _out(out) {}
  Read read_line(std::size_t max, std::string& line) override;
  bool write(std::string_view text) override;
  bool waiting() const override { return _at < _buffer.size(); }
  bool input_within(std::chrono::milliseconds wait) override;

 private:
  int _in;
  int _out;
  std::string _buffer;
  std::size_t _at = 0;
  bool _end = false;
};

// A fixed pool of threads with a bounded queue. Started by its constructor; stop() drains the
// queue and joins the threads, and the destructor calls it.
class ThreadPool final : public port::Executor {
 public:
  ThreadPool(std::size_t threads, std::size_t queue_bound);
  ~ThreadPool() override;
  void post(std::function<void()> task) override;
  void run_each(const std::function<void(std::size_t)>& task) override;
  std::size_t width() const override { return _threads.size(); }
  void stop();

 private:
  void run();

  std::size_t _bound;
  core::Mutex _mutex;
  core::Condition _changed;
  std::deque<std::function<void()>> _queue ARGUS_GUARDED_BY(_mutex);
  bool _stopping ARGUS_GUARDED_BY(_mutex) = false;
  std::vector<std::thread> _threads;
};

}  // namespace argus::system

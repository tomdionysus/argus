//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/system/system_runtime.h"

#include <sys/select.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <limits>
#include <sstream>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#endif

namespace argus::system {

std::chrono::nanoseconds SystemClock::steady() const { return std::chrono::steady_clock::now().time_since_epoch(); }

std::int64_t SystemClock::wall_seconds() const {
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::int64_t SystemClock::utc_offset(std::int64_t wall_seconds) const {
  const std::time_t t = static_cast<std::time_t>(wall_seconds);
  std::tm local{};
  if (::localtime_r(&t, &local) == nullptr) return 0;
  return local.tm_gmtoff;
}

std::optional<std::string> SystemEnvironment::variable(const std::string& name) const {
  const char* value = std::getenv(name.c_str());
  if (value == nullptr) return std::nullopt;
  return std::string(value);
}

std::string SystemEnvironment::current_directory() const {
  char buffer[4096];
  if (::getcwd(buffer, sizeof buffer) == nullptr) return "/";
  return buffer;
}

std::int64_t SystemEnvironment::process_id() const { return ::getpid(); }

namespace {

// The parent of a process, or 0 if it cannot be read.
std::int64_t parent_of(std::int64_t pid) {
#if defined(__APPLE__)
  int name[] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, static_cast<int>(pid)};
  struct kinfo_proc info{};
  std::size_t size = sizeof info;
  if (::sysctl(name, 4, &info, &size, nullptr, 0) != 0 || size == 0) return 0;
  return info.kp_eproc.e_ppid;
#else
  // /proc/<pid>/stat: pid (comm) state ppid ..., where comm may hold spaces and parentheses.
  std::ifstream in("/proc/" + std::to_string(pid) + "/stat");
  std::stringstream text;
  text << in.rdbuf();
  const std::string stat = text.str();
  const std::size_t close = stat.rfind(')');
  if (close == std::string::npos) return 0;
  std::istringstream rest(stat.substr(close + 1));
  std::string state;
  std::int64_t parent = 0;
  rest >> state >> parent;
  return parent;
#endif
}

}  // namespace

std::vector<std::int64_t> SystemEnvironment::ancestors(std::size_t depth) const {
  std::vector<std::int64_t> out;
  std::int64_t pid = ::getppid();
  while (out.size() < depth && pid > 1) {
    out.push_back(pid);
    pid = parent_of(pid);
  }
  return out;
}

std::optional<std::string> SystemEnvironment::executable() const {
#if defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (_NSGetExecutablePath(path.data(), &size) != 0) return std::nullopt;
  path.resize(path.find('\0') == std::string::npos ? path.size() : path.find('\0'));
#else
  const std::string path = "/proc/self/exe";
#endif
  char resolved[PATH_MAX];
  if (::realpath(path.c_str(), resolved) == nullptr) return std::nullopt;
  return std::string(resolved);
}

void StderrLog::write(port::Level level, std::string_view scope, std::string_view message) {
  if (level < _minimum) return;
  static constexpr const char* names[] = {"debug", "info", "warning", "error"};
  core::Lock lock(_mutex);
  std::fprintf(stderr, "argus %s [%.*s] %.*s\n", names[static_cast<int>(level)], static_cast<int>(scope.size()), scope.data(), static_cast<int>(message.size()),
               message.data());
}

port::Stream::Read StdioStream::read_line(std::size_t max, std::string& line) {
  line.clear();
  bool over = false;
  bool any = false;
  for (;;) {
    if (_at == _buffer.size()) {
      _buffer.clear();
      _at = 0;
      if (_end) break;
      char chunk[65536];
      const ssize_t got = ::read(_in, chunk, sizeof chunk);
      if (got < 0 && errno == EINTR) continue;
      if (got <= 0) {
        _end = true;
        break;
      }
      _buffer.assign(chunk, static_cast<std::size_t>(got));
    }
    const std::size_t newline = _buffer.find('\n', _at);
    const std::size_t stop = newline == std::string::npos ? _buffer.size() : newline;
    any = true;
    const std::size_t room = max > line.size() ? max - line.size() : 0;
    if (stop - _at > room) over = true;
    line.append(_buffer, _at, std::min(stop - _at, room));
    _at = newline == std::string::npos ? _buffer.size() : newline + 1;
    if (newline != std::string::npos) break;
  }
  if (!any) return Read::end;
  if (over) {
    line.clear();
    return Read::too_long;
  }
  if (!line.empty() && line.back() == '\r') line.pop_back();
  return Read::line;
}

// select, not poll: macOS's poll reports nothing on a named pipe whose writer has gone, so its end
// would never be seen.
bool StdioStream::input_within(std::chrono::milliseconds wait) {
  if (_at < _buffer.size() || _end) return true;
  if (_in < 0 || _in >= FD_SETSIZE) return true;  // cannot be waited on: the read itself waits
  const auto ms = std::clamp<std::chrono::milliseconds::rep>(wait.count(), 0, 24LL * 3600 * 1000);
  for (;;) {
    fd_set ready;
    FD_ZERO(&ready);
    FD_SET(_in, &ready);
    timeval timeout{static_cast<time_t>(ms / 1000), static_cast<suseconds_t>((ms % 1000) * 1000)};
    const int got = ::select(_in + 1, &ready, nullptr, nullptr, &timeout);
    if (got < 0 && errno == EINTR) continue;  // a signal: wait again
    return got != 0;                          // input, the end, or an error read_line will report as the end
  }
}

bool StdioStream::write(std::string_view text) {
  while (!text.empty()) {
    const ssize_t put = ::write(_out, text.data(), text.size());
    if (put < 0 && errno == EINTR) continue;
    if (put <= 0) return false;
    text.remove_prefix(static_cast<std::size_t>(put));
  }
  return true;
}

ThreadPool::ThreadPool(std::size_t threads, std::size_t queue_bound) : _bound(queue_bound) {
  for (std::size_t i = 0; i < std::max<std::size_t>(threads, 1); ++i) _threads.emplace_back([this] { run(); });
}

ThreadPool::~ThreadPool() { stop(); }

void ThreadPool::post(std::function<void()> task) {
  core::Lock lock(_mutex);
  _changed.wait(_mutex, [&]() ARGUS_REQUIRES(_mutex) { return _stopping || _queue.size() < _bound; });
  if (_stopping) return;
  _queue.push_back(std::move(task));
  _changed.notify_all();
}

// Its tasks go to the queue's front, past the bound: there are only as many as the threads, and a
// stopping pool still runs what is queued.
void ThreadPool::run_each(const std::function<void(std::size_t)>& task) {
  const std::size_t n = _threads.size();
  std::size_t done = 0;
  core::Lock lock(_mutex);
  for (std::size_t w = n; w-- > 0;) {
    _queue.push_front([this, &task, &done, w] {
      task(w);
      core::Lock finished(_mutex);
      ++done;
      _changed.notify_all();
    });
  }
  _changed.notify_all();
  _changed.wait(_mutex, [&]() ARGUS_REQUIRES(_mutex) { return done == n; });
}

void ThreadPool::stop() {
  {
    core::Lock lock(_mutex);
    if (_stopping && _threads.empty()) return;
    _stopping = true;
    _changed.notify_all();
  }
  for (auto& thread : _threads) {
    if (thread.joinable()) thread.join();
  }
  _threads.clear();
}

void ThreadPool::run() {
  for (;;) {
    std::function<void()> task;
    {
      core::Lock lock(_mutex);
      _changed.wait(_mutex, [&]() ARGUS_REQUIRES(_mutex) { return _stopping || !_queue.empty(); });
      if (_queue.empty()) return;
      task = std::move(_queue.front());
      _queue.pop_front();
      _changed.notify_all();
    }
    task();
  }
}

}  // namespace argus::system

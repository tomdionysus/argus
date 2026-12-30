//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/system/system_process.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>

extern char** environ;

namespace argus::system {

namespace {

bool private_pipe(int fds[2]) {
#if defined(__linux__)
  return ::pipe2(fds, O_CLOEXEC) == 0;
#else
  if (::pipe(fds) != 0) return false;
  ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
  ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
  return true;
#endif
}

}  // namespace

std::string SystemProcess::replace(const std::vector<std::string>& argv) {
  if (argv.empty()) return "nothing to run";
  std::fflush(nullptr);
  std::vector<char*> args;
  for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  ::execv(args[0], args.data());
  return std::strerror(errno);
}

port::ProcessResult SystemProcess::run(const std::vector<std::string>& argv, const std::string& directory, std::chrono::milliseconds deadline,
                                       std::size_t max_output) {
  port::ProcessResult result;
  if (argv.empty()) return result;
  // Every end is close-on-exec, so no other child, nor a binary this process is replaced by,
  // holds a pipe open; the child's own ends are put on 1 and 2 by dup2, which clears the flag.
  int pipe_fds[2];
  if (!private_pipe(pipe_fds)) return result;
  int err_fds[2];
  if (!private_pipe(err_fds)) {
    ::close(pipe_fds[0]);
    ::close(pipe_fds[1]);
    return result;
  }

  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_adddup2(&actions, pipe_fds[1], 1);
  posix_spawn_file_actions_adddup2(&actions, err_fds[1], 2);
  posix_spawn_file_actions_addclose(&actions, pipe_fds[1]);
  posix_spawn_file_actions_addclose(&actions, err_fds[1]);
  // The child starts in `directory`: run it as `git -C directory ...` style by chdir in a
  // wrapper would need a shell, so the directory is passed to posix_spawn where it can be.
#if defined(__APPLE__) || (defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 29)))
  posix_spawn_file_actions_addchdir_np(&actions, directory.c_str());
#endif

  posix_spawnattr_t attributes;
  posix_spawnattr_init(&attributes);
#if defined(__APPLE__)
  // The child gets 0, 1 and 2 and nothing else this process holds.
  posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
#endif

  std::vector<char*> args;
  for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  pid_t pid = 0;
  const int spawned = ::posix_spawnp(&pid, args[0], &actions, &attributes, args.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  posix_spawnattr_destroy(&attributes);
  ::close(pipe_fds[1]);
  ::close(err_fds[1]);
  if (spawned != 0) {
    ::close(pipe_fds[0]);
    ::close(err_fds[0]);
    return result;
  }
  result.started = true;

  // Both pipes are read until both close, so a child never blocks on a full stderr.
  const auto start = std::chrono::steady_clock::now();
  char buffer[65536];
  bool out_open = true;
  bool err_open = true;
  while (out_open || err_open) {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    if (elapsed >= deadline) {
      result.timed_out = true;
      ::kill(pid, SIGKILL);
      break;
    }
    pollfd p[2] = {{out_open ? pipe_fds[0] : -1, POLLIN, 0}, {err_open ? err_fds[0] : -1, POLLIN, 0}};
    const int ready = ::poll(p, 2, static_cast<int>((deadline - elapsed).count()));
    if (ready < 0 && errno == EINTR) continue;
    if (ready <= 0) continue;
    if (err_open && (p[1].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
      const ssize_t got = ::read(err_fds[0], buffer, sizeof buffer);
      if (got < 0 && errno == EINTR) continue;
      if (got <= 0) {
        err_open = false;
      } else {
        const std::size_t room = port::kMaxErrorOutput > result.err.size() ? port::kMaxErrorOutput - result.err.size() : 0;
        result.err.append(buffer, std::min(room, static_cast<std::size_t>(got)));
      }
    }
    if (out_open && (p[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
      const ssize_t got = ::read(pipe_fds[0], buffer, sizeof buffer);
      if (got < 0 && errno == EINTR) continue;
      if (got <= 0) {
        out_open = false;
        continue;
      }
      const std::size_t room = max_output > result.out.size() ? max_output - result.out.size() : 0;
      if (static_cast<std::size_t>(got) > room) {
        result.out.append(buffer, room);
        result.truncated = true;
        ::kill(pid, SIGKILL);
        break;
      }
      result.out.append(buffer, static_cast<std::size_t>(got));
    }
  }
  ::close(pipe_fds[0]);
  ::close(err_fds[0]);
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  result.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  return result;
}

}  // namespace argus::system

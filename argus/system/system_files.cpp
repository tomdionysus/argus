//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/system/system_files.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <thread>
#include <utility>

namespace argus::system {

namespace {

std::runtime_error failure(const std::string& what, const std::string& path) { return std::runtime_error(what + " " + path + ": " + std::strerror(errno)); }

std::int64_t mtime_of(const struct stat& st) {
#if defined(__APPLE__)
  return static_cast<std::int64_t>(st.st_mtimespec.tv_sec) * 1000000000 + st.st_mtimespec.tv_nsec;
#else
  return static_cast<std::int64_t>(st.st_mtim.tv_sec) * 1000000000 + st.st_mtim.tv_nsec;
#endif
}

class Descriptor {
 public:
  explicit Descriptor(int fd) : _fd(fd) {}
  ~Descriptor() {
    if (_fd >= 0) ::close(_fd);
  }
  Descriptor(const Descriptor&) = delete;
  Descriptor& operator=(const Descriptor&) = delete;
  int get() const { return _fd; }
  int release() { return std::exchange(_fd, -1); }

 private:
  int _fd;
};

class MappedFile final : public port::Mapped {
 public:
  MappedFile(void* data, std::size_t size) : _data(data), _size(size) {}
  ~MappedFile() override { ::munmap(_data, _size); }
  std::string_view bytes() const override { return {static_cast<const char*>(_data), _size}; }

 private:
  void* _data;
  std::size_t _size;
};

class HeldLock final : public port::FileLock {
 public:
  explicit HeldLock(int fd) : _fd(fd) {}
  ~HeldLock() override {
    ::flock(_fd, LOCK_UN);
    ::close(_fd);
  }

 private:
  int _fd;
};

}  // namespace

port::FileInfo SystemFiles::stat(const std::string& path) {
  struct stat st{};
  port::FileInfo info;
  if (::stat(path.c_str(), &st) != 0) return info;
  info.exists = true;
  info.regular = S_ISREG(st.st_mode);
  info.directory = S_ISDIR(st.st_mode);
  info.size = static_cast<std::uint64_t>(st.st_size);
  info.mtime_ns = mtime_of(st);
  info.inode = static_cast<std::uint64_t>(st.st_ino);
  return info;
}

std::optional<std::string> SystemFiles::read(const std::string& path, std::size_t limit) {
  Descriptor fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
  if (fd.get() < 0) {
    if (errno == ENOENT || errno == ENOTDIR) return std::nullopt;
    throw failure("cannot open", path);
  }
  std::string out;
  char buffer[65536];
  while (out.size() < limit) {
    const std::size_t want = std::min(sizeof buffer, limit - out.size());
    const ssize_t got = ::read(fd.get(), buffer, want);
    if (got < 0) {
      if (errno == EINTR) continue;
      throw failure("cannot read", path);
    }
    if (got == 0) break;
    out.append(buffer, static_cast<std::size_t>(got));
  }
  return out;
}

std::shared_ptr<const port::Mapped> SystemFiles::map(const std::string& path) {
  Descriptor fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
  if (fd.get() < 0) {
    if (errno == ENOENT || errno == ENOTDIR) return nullptr;
    throw failure("cannot open", path);
  }
  struct stat st{};
  if (::fstat(fd.get(), &st) != 0) throw failure("cannot stat", path);
  if (st.st_size <= 0) return nullptr;
  void* data = ::mmap(nullptr, static_cast<std::size_t>(st.st_size), PROT_READ, MAP_PRIVATE, fd.get(), 0);
  if (data == MAP_FAILED) throw failure("cannot map", path);
  return std::make_shared<MappedFile>(data, static_cast<std::size_t>(st.st_size));
}

std::optional<std::string> SystemFiles::real_path(const std::string& path) {
  char* resolved = ::realpath(path.c_str(), nullptr);
  if (resolved == nullptr) return std::nullopt;
  std::string out(resolved);
  std::free(resolved);
  return out;
}

std::vector<port::DirectoryEntry> SystemFiles::list(const std::string& directory) {
  std::vector<port::DirectoryEntry> out;
  DIR* dir = ::opendir(directory.c_str());
  if (dir == nullptr) return out;
  while (const dirent* entry = ::readdir(dir)) {
    const std::string name = entry->d_name;
    if (name == "." || name == "..") continue;
    port::DirectoryEntry item{name, false, false};
    if (entry->d_type == DT_DIR) {
      item.directory = true;
    } else if (entry->d_type == DT_REG) {
      item.regular = true;
    } else if (entry->d_type == DT_UNKNOWN || entry->d_type == DT_LNK) {
      const auto info = stat(directory + "/" + name);
      item.directory = info.directory && entry->d_type != DT_LNK;
      item.regular = info.regular;
    }
    out.push_back(std::move(item));
  }
  ::closedir(dir);
  return out;
}

void SystemFiles::append(const std::string& path, std::string_view bytes) {
  Descriptor fd(::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600));
  if (fd.get() < 0) throw failure("cannot open", path);
  // One write, so that another process's line lands before or after this one, never inside it.
  for (;;) {
    const ssize_t put = ::write(fd.get(), bytes.data(), bytes.size());
    if (put < 0 && errno == EINTR) continue;
    if (put < 0 || static_cast<std::size_t>(put) != bytes.size()) throw failure("cannot append to", path);
    return;
  }
}

void SystemFiles::write_atomic(const std::string& path, std::string_view bytes) {
  const std::string temporary = path + ".tmp." + std::to_string(::getpid()) + "." + std::to_string(_temporaries.fetch_add(1));
  Descriptor fd(::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644));
  if (fd.get() < 0) throw failure("cannot create", temporary);
  std::size_t done = 0;
  while (done < bytes.size()) {
    const ssize_t put = ::write(fd.get(), bytes.data() + done, bytes.size() - done);
    if (put < 0) {
      if (errno == EINTR) continue;
      ::unlink(temporary.c_str());
      throw failure("cannot write", temporary);
    }
    done += static_cast<std::size_t>(put);
  }
  if (::fsync(fd.get()) != 0) {
    ::unlink(temporary.c_str());
    throw failure("cannot flush", temporary);
  }
  ::close(fd.release());
  if (::rename(temporary.c_str(), path.c_str()) != 0) {
    ::unlink(temporary.c_str());
    throw failure("cannot rename into", path);
  }
}

void SystemFiles::make_directories(const std::string& path) {
  for (std::size_t i = 1; i <= path.size(); ++i) {
    if (i == path.size() || path[i] == '/') {
      const std::string prefix = path.substr(0, i);
      if (::mkdir(prefix.c_str(), 0755) != 0 && errno != EEXIST) throw failure("cannot create directory", prefix);
    }
  }
}

void SystemFiles::remove(const std::string& path) {
  struct stat st{};
  if (::lstat(path.c_str(), &st) != 0) return;
  if (S_ISDIR(st.st_mode)) {
    for (const auto& entry : list(path)) remove(path + "/" + entry.name);
    if (::rmdir(path.c_str()) != 0 && errno != ENOENT) throw failure("cannot remove", path);
  } else if (::unlink(path.c_str()) != 0 && errno != ENOENT) {
    throw failure("cannot remove", path);
  }
}

std::unique_ptr<port::FileLock> SystemFiles::lock(const std::string& path, std::chrono::milliseconds deadline) {
  Descriptor fd(::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644));
  if (fd.get() < 0) throw failure("cannot open lock", path);
  // flock has no timeout: try, and back off, until the deadline.
  auto waited = std::chrono::milliseconds(0);
  auto pause = std::chrono::milliseconds(1);
  while (::flock(fd.get(), LOCK_EX | LOCK_NB) != 0) {
    if (errno != EWOULDBLOCK && errno != EINTR) throw failure("cannot lock", path);
    if (waited >= deadline) return nullptr;
    std::this_thread::sleep_for(pause);
    waited += pause;
    pause = std::min(pause * 2, std::chrono::milliseconds(50));
  }
  return std::make_unique<HeldLock>(fd.release());
}

}  // namespace argus::system

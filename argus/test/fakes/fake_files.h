//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// An in-memory file system for the tests: the fake of port::Files. Directories exist when a
// file under them does, or when made. Every write is counted, so a test can show that a query
// wrote nothing.

#include <functional>
#include <map>
#include <set>

#include "argus/core/thread_safety.h"
#include "argus/port/files.h"

namespace argus::test {

class FakeFiles final : public port::Files {
 public:
  // Puts a file, with an mtime that changes on every put unless one is given.
  void put(const std::string& path, std::string bytes, std::int64_t mtime_ns = 0);
  void erase(const std::string& path);
  bool has(const std::string& path) const;
  std::string bytes_of(const std::string& path) const;
  std::size_t writes() const;
  // Makes lock() on this path fail, as if another process held it. A lock() also fails while the
  // lock an earlier lock() of the path gave is alive, without waiting.
  void hold_lock(const std::string& path, bool held);
  // Called with the path on each lock() before it is granted, as another process might take the
  // lock first and do its work meanwhile. Set it before the files are shared between threads.
  std::function<void(const std::string& path)> before_lock;
  // A link: paths at or under `from` lead to the same place under `to`.
  void alias(const std::string& from, const std::string& to);

  port::FileInfo stat(const std::string& path) override;
  std::optional<std::string> read(const std::string& path, std::size_t limit) override;
  std::shared_ptr<const port::Mapped> map(const std::string& path) override;
  std::vector<port::DirectoryEntry> list(const std::string& directory) override;
  std::optional<std::string> real_path(const std::string& path) override;
  void write_atomic(const std::string& path, std::string_view bytes) override;
  void append(const std::string& path, std::string_view bytes) override;
  void make_directories(const std::string& path) override;
  void remove(const std::string& path) override;
  std::unique_ptr<port::FileLock> lock(const std::string& path, std::chrono::milliseconds deadline) override;

 private:
  struct Entry {
    std::shared_ptr<const std::string> bytes;
    std::int64_t mtime_ns = 0;
    std::uint64_t inode = 0;
  };
  bool is_directory(const std::string& path) const ARGUS_REQUIRES(_mutex);

  mutable core::Mutex _mutex;
  std::map<std::string, Entry> _files ARGUS_GUARDED_BY(_mutex);
  std::set<std::string> _directories ARGUS_GUARDED_BY(_mutex);
  std::set<std::string> _held ARGUS_GUARDED_BY(_mutex);
  std::set<std::string> _taken ARGUS_GUARDED_BY(_mutex);  // by a lock() whose FakeLock lives
  std::map<std::string, std::string> _aliases ARGUS_GUARDED_BY(_mutex);
  std::int64_t _tick ARGUS_GUARDED_BY(_mutex) = 1;
  std::size_t _writes ARGUS_GUARDED_BY(_mutex) = 0;
};

}  // namespace argus::test

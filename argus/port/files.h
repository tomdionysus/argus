//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The file system port: everything Argus does to files goes through it, so the indexer, the
// store and the queries run against an in-memory fake in the tests. Paths are absolute.
//
// Thread safety: every operation may be called from any thread.
// Waits: lock() waits for at most its deadline; nothing else waits on another process.

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace argus::port {

struct FileInfo {
  bool exists = false;
  bool regular = false;
  bool directory = false;
  std::uint64_t size = 0;
  std::int64_t mtime_ns = 0;
  std::uint64_t inode = 0;
};

struct DirectoryEntry {
  std::string name;
  bool directory = false;
  bool regular = false;
};

// A read-only view of a whole file, valid for the life of the object.
class Mapped {
 public:
  virtual ~Mapped() = default;
  virtual std::string_view bytes() const = 0;
};

// An advisory exclusive lock, released when the object is destroyed.
class FileLock {
 public:
  virtual ~FileLock() = default;
};

class Files {
 public:
  virtual ~Files() = default;

  // Follows symbolic links. A path that does not exist gives exists == false.
  virtual FileInfo stat(const std::string& path) = 0;
  // The file's bytes, or nothing if it does not exist. At most `limit` bytes are read; a longer
  // file gives its first `limit` bytes. Throws std::runtime_error if it exists and cannot be read.
  virtual std::optional<std::string> read(const std::string& path, std::size_t limit) = 0;
  // The file mapped read-only, or null if it does not exist or is empty.
  virtual std::shared_ptr<const Mapped> map(const std::string& path) = 0;
  // The entries of a directory, or none if it does not exist.
  virtual std::vector<DirectoryEntry> list(const std::string& directory) = 0;
  // The absolute path with every link, `.` and `..` resolved, or nothing if it does not exist.
  virtual std::optional<std::string> real_path(const std::string& path) = 0;

  // Writes the bytes to a temporary beside the path, flushes it and renames it into place.
  virtual void write_atomic(const std::string& path, std::string_view bytes) = 0;
  // Appends the bytes in one write to the end of the file, creating it (readable by its owner only)
  // if missing, so that lines appended by several processes never interleave. Throws
  // std::runtime_error if it cannot.
  virtual void append(const std::string& path, std::string_view bytes) = 0;
  virtual void make_directories(const std::string& path) = 0;
  // Removes a file, or a directory and everything under it. Missing is not an error.
  virtual void remove(const std::string& path) = 0;

  // Takes the advisory lock on `path` (created if missing), or returns null if another holder
  // keeps it past the deadline.
  virtual std::unique_ptr<FileLock> lock(const std::string& path, std::chrono::milliseconds deadline) = 0;
};

}  // namespace argus::port

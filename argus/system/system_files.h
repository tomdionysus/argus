//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The real file system, by POSIX calls: the adapter of port::Files.

#include <atomic>

#include "argus/port/files.h"

namespace argus::system {

class SystemFiles final : public port::Files {
 public:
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
  std::atomic<std::uint64_t> _temporaries{0};  // names each temporary uniquely within the process
};

}  // namespace argus::system

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/test/fakes/fake_files.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace argus::test {

namespace {

class Held final : public port::Mapped {
 public:
  explicit Held(std::shared_ptr<const std::string> bytes) : _bytes(std::move(bytes)) {}
  std::string_view bytes() const override { return *_bytes; }

 private:
  std::shared_ptr<const std::string> _bytes;
};

// Released when destroyed, as flock is when its holder closes the file or dies.
class FakeLock final : public port::FileLock {
 public:
  explicit FakeLock(std::function<void()> release) : _release(std::move(release)) {}
  ~FakeLock() override { _release(); }

 private:
  std::function<void()> _release;
};

}  // namespace

void FakeFiles::put(const std::string& path, std::string bytes, std::int64_t mtime_ns) {
  core::Lock lock(_mutex);
  auto& entry = _files[path];
  entry.bytes = std::make_shared<const std::string>(std::move(bytes));
  entry.mtime_ns = mtime_ns != 0 ? mtime_ns : ++_tick * 1000;
  if (entry.inode == 0) entry.inode = static_cast<std::uint64_t>(++_tick);
}

void FakeFiles::erase(const std::string& path) {
  core::Lock lock(_mutex);
  _files.erase(path);
}

bool FakeFiles::has(const std::string& path) const {
  core::Lock lock(_mutex);
  return _files.count(path) > 0;
}

std::string FakeFiles::bytes_of(const std::string& path) const {
  core::Lock lock(_mutex);
  const auto it = _files.find(path);
  return it == _files.end() ? std::string() : *it->second.bytes;
}

std::size_t FakeFiles::writes() const {
  core::Lock lock(_mutex);
  return _writes;
}

void FakeFiles::hold_lock(const std::string& path, bool held) {
  core::Lock lock(_mutex);
  if (held) {
    _held.insert(path);
  } else {
    _held.erase(path);
  }
}

void FakeFiles::alias(const std::string& from, const std::string& to) {
  core::Lock lock(_mutex);
  _aliases[from] = to;
}

std::optional<std::string> FakeFiles::real_path(const std::string& path) {
  if (path.empty() || path.front() != '/') return std::nullopt;
  std::vector<std::string> parts;
  std::size_t at = 1;
  while (at <= path.size()) {
    const std::size_t slash = std::min(path.find('/', at), path.size());
    const std::string part = path.substr(at, slash - at);
    if (part == "..") {
      if (!parts.empty()) parts.pop_back();
    } else if (!part.empty() && part != ".") {
      parts.push_back(part);
    }
    at = slash + 1;
  }
  std::string out;
  for (const auto& part : parts) out += "/" + part;
  if (out.empty()) out = "/";
  core::Lock lock(_mutex);
  for (const auto& [from, to] : _aliases) {
    if (out == from || out.compare(0, from.size() + 1, from + "/") == 0) {
      out = to + out.substr(from.size());
      break;
    }
  }
  if (_files.count(out) == 0 && !is_directory(out)) return std::nullopt;
  return out;
}

bool FakeFiles::is_directory(const std::string& path) const {
  if (path == "/" || _directories.count(path) > 0) return true;
  const std::string prefix = path + "/";
  const auto it = _files.lower_bound(prefix);
  return it != _files.end() && it->first.compare(0, prefix.size(), prefix) == 0;
}

port::FileInfo FakeFiles::stat(const std::string& path) {
  core::Lock lock(_mutex);
  port::FileInfo info;
  const auto it = _files.find(path);
  if (it != _files.end()) {
    info.exists = true;
    info.regular = true;
    info.size = it->second.bytes->size();
    info.mtime_ns = it->second.mtime_ns;
    info.inode = it->second.inode;
  } else if (is_directory(path)) {
    info.exists = true;
    info.directory = true;
  }
  return info;
}

std::optional<std::string> FakeFiles::read(const std::string& path, std::size_t limit) {
  core::Lock lock(_mutex);
  const auto it = _files.find(path);
  if (it == _files.end()) return std::nullopt;
  return it->second.bytes->substr(0, limit);
}

std::shared_ptr<const port::Mapped> FakeFiles::map(const std::string& path) {
  core::Lock lock(_mutex);
  const auto it = _files.find(path);
  if (it == _files.end() || it->second.bytes->empty()) return nullptr;
  return std::make_shared<Held>(it->second.bytes);
}

std::vector<port::DirectoryEntry> FakeFiles::list(const std::string& directory) {
  core::Lock lock(_mutex);
  std::map<std::string, port::DirectoryEntry> seen;
  const std::string prefix = directory == "/" ? "/" : directory + "/";
  const auto add = [&](const std::string& path, bool file) {
    if (path.compare(0, prefix.size(), prefix) != 0 || path.size() == prefix.size()) return;
    const std::string rest = path.substr(prefix.size());
    const auto slash = rest.find('/');
    const std::string name = rest.substr(0, slash);
    auto& entry = seen[name];
    entry.name = name;
    if (slash != std::string::npos || !file) {
      entry.directory = true;
    } else {
      entry.regular = true;
    }
  };
  for (const auto& [path, entry] : _files) add(path, true);
  for (const auto& path : _directories) add(path, false);
  std::vector<port::DirectoryEntry> out;
  for (auto& [name, entry] : seen) out.push_back(entry);
  return out;
}

void FakeFiles::write_atomic(const std::string& path, std::string_view bytes) {
  {
    core::Lock lock(_mutex);
    ++_writes;
  }
  put(path, std::string(bytes));
}

void FakeFiles::append(const std::string& path, std::string_view bytes) {
  core::Lock lock(_mutex);
  ++_writes;
  auto& entry = _files[path];
  std::string whole = entry.bytes ? *entry.bytes : std::string();
  whole += bytes;
  entry.bytes = std::make_shared<const std::string>(std::move(whole));
  entry.mtime_ns = ++_tick * 1000;
  if (entry.inode == 0) entry.inode = static_cast<std::uint64_t>(++_tick);
}

void FakeFiles::make_directories(const std::string& path) {
  core::Lock lock(_mutex);
  ++_writes;
  for (std::size_t i = 1; i <= path.size(); ++i) {
    if (i == path.size() || path[i] == '/') _directories.insert(path.substr(0, i));
  }
}

void FakeFiles::remove(const std::string& path) {
  core::Lock lock(_mutex);
  ++_writes;
  const std::string prefix = path + "/";
  for (auto it = _files.begin(); it != _files.end();) {
    it = (it->first == path || it->first.compare(0, prefix.size(), prefix) == 0) ? _files.erase(it) : std::next(it);
  }
  for (auto it = _directories.begin(); it != _directories.end();) {
    it = (*it == path || it->compare(0, prefix.size(), prefix) == 0) ? _directories.erase(it) : std::next(it);
  }
}

std::unique_ptr<port::FileLock> FakeFiles::lock(const std::string& path, std::chrono::milliseconds) {
  if (before_lock) before_lock(path);
  core::Lock lock(_mutex);
  if (_held.count(path) > 0 || _taken.count(path) > 0) return nullptr;
  _taken.insert(path);
  return std::make_unique<FakeLock>([this, path] {
    core::Lock again(_mutex);
    _taken.erase(path);
  });
}

}  // namespace argus::test

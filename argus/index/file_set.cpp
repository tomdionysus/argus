//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/file_set.h"

#include <algorithm>
#include <array>

namespace argus::index {

namespace {

// Directories a walk never enters: version control, and dependency and tool output whose names
// are not used for anything else.
constexpr std::array<std::string_view, 18> kSkippedDirectories = {
    ".git",  ".hg",   ".svn",        ".jj",         "node_modules",      "bower_components",
    ".venv", "venv",  "__pycache__", ".mypy_cache", ".pytest_cache",     ".ruff_cache",
    ".tox",  ".next", ".gradle",     ".cache",      "cmake-build-debug", "cmake-build-release",
};

// Names build tools write to that are also used for source (Boost's tools/build): a walk leaves
// such a directory out only when it holds a build tool's marker.
constexpr std::array<std::string_view, 4> kBuildNames = {"build", "out", "dist", "target"};
constexpr std::array<std::string_view, 4> kBuildMarkers = {"CMakeCache.txt", "build.ninja", ".ninja_log", "CACHEDIR.TAG"};

constexpr std::size_t kMaxDepth = 64;
constexpr std::size_t kBytesPerPath = 256;

std::string without_trailing_slash(std::string path) {
  while (path.size() > 1 && path.back() == '/') path.pop_back();
  return path;
}

std::string narrow_advice(const std::string& root) {
  return "exclude part of it in ~/.config/argus/config.yaml, under roots: \"" + root + "\": exclude: [<directory>, ...]";
}

}  // namespace

std::string find_root(port::Files& files, const std::string& start) {
  const std::string from = without_trailing_slash(start);
  std::string dir = from;
  while (true) {
    if (files.stat(dir == "/" ? "/.git" : dir + "/.git").exists) return dir;
    if (dir == "/") return from;
    const auto slash = dir.rfind('/');
    dir = slash == 0 ? "/" : dir.substr(0, slash);
  }
}

bool excluded(std::string_view path, std::string_view exclusion) {
  while (!exclusion.empty() && exclusion.back() == '/') exclusion.remove_suffix(1);
  if (exclusion.empty() || path.substr(0, exclusion.size()) != exclusion) return false;
  return path.size() == exclusion.size() || path[exclusion.size()] == '/';
}

FileList FileSet::list(const std::string& root, const FileSetOptions& options) {
  FileList out;
  if (!_files.stat(root + "/.git").exists || !from_git(root, options, out)) {
    walk(root, options, out);
  }
  if (!out.error.empty()) return out;

  std::sort(out.paths.begin(), out.paths.end());
  out.paths.erase(std::unique(out.paths.begin(), out.paths.end()), out.paths.end());
  std::erase_if(out.paths, [&](const std::string& path) {
    return std::any_of(options.exclusions.begin(), options.exclusions.end(), [&](const std::string& e) { return excluded(path, e); });
  });
  if (out.paths.size() > options.max_files) {
    out.error =
        root + " holds " + std::to_string(out.paths.size()) + " files, over the bound of " + std::to_string(options.max_files) + "; " + narrow_advice(root);
    out.paths.clear();
    return out;
  }
  out.ok = true;
  return out;
}

bool FileSet::from_git(const std::string& root, const FileSetOptions& options, FileList& out) {
  // Twice the bound in paths, so that exclusions can still bring an over-full listing under it.
  const std::size_t max_output = 2 * options.max_files * kBytesPerPath;
  const port::ProcessResult result =
      _process.run({"git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"}, root, options.git_deadline, max_output);
  if (!result.started || result.timed_out || result.status != 0) {
    out.note = "git could not list " + root + (result.timed_out ? " in time" : "") + "; walked the tree instead";
    return false;
  }
  if (result.truncated) {
    out.error = root + " lists more files than Argus reads; " + narrow_advice(root);
    return true;
  }
  std::string_view rest = result.out;
  while (!rest.empty()) {
    const auto end = std::min(rest.find('\0'), rest.size());
    if (end > 0) out.paths.emplace_back(rest.substr(0, end));
    rest.remove_prefix(std::min(end + 1, rest.size()));
  }
  out.from_git = true;
  return true;
}

bool FileSet::skipped(const std::string& path, std::string_view name) {
  if (std::find(kSkippedDirectories.begin(), kSkippedDirectories.end(), name) != kSkippedDirectories.end()) return true;
  if (std::find(kBuildNames.begin(), kBuildNames.end(), name) == kBuildNames.end()) return false;
  return std::any_of(kBuildMarkers.begin(), kBuildMarkers.end(), [&](std::string_view marker) { return _files.stat(path + "/" + std::string(marker)).exists; });
}

void FileSet::walk(const std::string& root, const FileSetOptions& options, FileList& out) {
  struct Pending {
    std::string relative;
    std::size_t depth;
  };
  std::vector<Pending> pending{{"", 0}};
  while (!pending.empty()) {
    const Pending dir = std::move(pending.back());
    pending.pop_back();
    for (const port::DirectoryEntry& entry : _files.list(dir.relative.empty() ? root : root + "/" + dir.relative)) {
      const std::string relative = dir.relative.empty() ? entry.name : dir.relative + "/" + entry.name;
      const bool skip = std::any_of(options.exclusions.begin(), options.exclusions.end(), [&](const std::string& e) { return excluded(relative, e); });
      if (skip) continue;
      if (entry.directory) {
        if (!skipped(root + "/" + relative, entry.name) && dir.depth + 1 < kMaxDepth) pending.push_back({relative, dir.depth + 1});
      } else if (entry.regular) {
        out.paths.push_back(relative);
        if (out.paths.size() > options.max_files) {
          out.error = root + " holds more than " + std::to_string(options.max_files) + " files; " + narrow_advice(root);
          out.paths.clear();
          return;
        }
      }
    }
  }
}

}  // namespace argus::index

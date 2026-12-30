//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The file set of a root: which files Argus indexes. In a git repository, what git says: the
// tracked files and the untracked ones that are not ignored; no .gitignore is parsed here.
// Elsewhere, a walk of the tree less a built-in list of build and dependency directories. Then
// the root's exclusions, and the bound on the number of files.
//
// Thread safety: none; one caller at a time. Waits: git runs for at most the given deadline.

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

#include "argus/port/files.h"
#include "argus/port/process.h"

namespace argus::index {

// The nearest directory at or above `start` that holds a .git (a directory, or the file a
// worktree has), or `start` itself when there is none. Both are absolute, without a trailing /.
std::string find_root(port::Files& files, const std::string& start);

// True when `path` (relative, '/'-separated) is `exclusion` or lies under it. An exclusion is a
// path relative to the root, matched by whole components.
bool excluded(std::string_view path, std::string_view exclusion);

struct FileSetOptions {
  std::vector<std::string> exclusions{};
  std::size_t max_files = 200'000;
  std::chrono::milliseconds git_deadline{30'000};
};

struct FileList {
  bool ok = false;
  bool from_git = false;
  std::vector<std::string> paths;  // relative to the root, sorted, each once
  std::string error;               // when !ok: why, and what to do about it
  std::string note;                // when ok: anything the caller should log
};

class FileSet {
 public:
  FileSet(port::Files& files, port::Process& process) : _files(files), _process(process) {}

  FileList list(const std::string& root, const FileSetOptions& options);

 private:
  bool from_git(const std::string& root, const FileSetOptions& options, FileList& out);
  void walk(const std::string& root, const FileSetOptions& options, FileList& out);
  // Whether a walk leaves out the directory at `path`, named `name`.
  bool skipped(const std::string& path, std::string_view name);

  port::Files& _files;
  port::Process& _process;
};

}  // namespace argus::index

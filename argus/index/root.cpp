//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/root.h"

#include <algorithm>
#include <cstddef>
#include <exception>

#include "argus/index/file_set.h"

namespace argus::index {
namespace {

constexpr std::size_t kMaxRefFile = 1 << 16;
constexpr std::size_t kMaxPackedRefs = 1 << 24;
constexpr std::size_t kShortHash = 7;

std::string without_trailing_slash(std::string path) {
  while (path.size() > 1 && path.back() == '/') path.pop_back();
  return path;
}

// Whether `path` is `prefix` or lies under it, by whole components.
bool within(const std::string& path, const std::string& prefix) {
  if (prefix == "/") return true;
  if (path.compare(0, prefix.size(), prefix) != 0) return false;
  return path.size() == prefix.size() || path[prefix.size()] == '/';
}

std::string resolved(port::Files& files, const std::string& path) { return files.real_path(path).value_or(without_trailing_slash(path)); }

std::optional<std::string> read_trimmed(port::Files& files, const std::string& path, std::size_t limit) {
  std::optional<std::string> text;
  try {
    text = files.read(path, limit);
  } catch (const std::exception&) {
    return std::nullopt;
  }
  if (!text) return std::nullopt;
  while (!text->empty() && (text->back() == '\n' || text->back() == '\r' || text->back() == ' ')) text->pop_back();
  return text;
}

std::string short_hash(const std::string& hash) { return hash.substr(0, kShortHash); }

// The hash a ref names, loose or packed; empty when it has none yet.
std::string ref_hash(port::Files& files, const std::string& git_dir, const std::string& common, const std::string& ref) {
  if (auto loose = read_trimmed(files, git_dir + "/" + ref, kMaxRefFile)) return *loose;
  if (common != git_dir) {
    if (auto loose = read_trimmed(files, common + "/" + ref, kMaxRefFile)) return *loose;
  }
  const auto packed = read_trimmed(files, common + "/packed-refs", kMaxPackedRefs);
  if (!packed) return "";
  std::size_t at = 0;
  while (at < packed->size()) {
    const std::size_t end = std::min(packed->find('\n', at), packed->size());
    const std::string_view line(packed->data() + at, end - at);
    const std::size_t space = line.find(' ');
    if (space != std::string_view::npos && line.substr(space + 1) == ref) return std::string(line.substr(0, space));
    at = end + 1;
  }
  return "";
}

}  // namespace

std::optional<std::string> resolve_root(port::Files& files, port::Process& process, const Config& config, const std::string& cwd,
                                        const std::string& session_root, std::string_view requested, std::string& error) {
  if (requested.empty()) {
    error = "root is empty: give a path or the name of a tree";
    return std::nullopt;
  }
  const auto tree = config.trees.find(std::string(requested));
  const bool named = tree != config.trees.end();
  const std::string path = named ? tree->second : requested.front() == '/' ? std::string(requested) : cwd + "/" + std::string(requested);
  const std::string said = named ? "the tree " + tree->first + ", " + path : path;
  const auto real = files.real_path(path);
  const port::FileInfo info = real ? files.stat(*real) : port::FileInfo{};
  if (!info.exists) {
    error = said + ": no such directory";
    return std::nullopt;
  }
  if (!info.directory) {
    error = said + " is a file, not a directory";
    return std::nullopt;
  }
  // A tree is the directory it names; a path goes to the top of its work tree, unless that work
  // tree ignores it: then it is in none, and answering from the tree around it would answer from
  // files it does not hold. When git cannot say, the path goes to the top.
  std::string root = named ? *real : find_root(files, *real);
  if (!named && root != *real) {
    const port::ProcessResult ignored = process.run({"git", "check-ignore", "-q", "--", *real}, root, ignore_deadline, 0);
    if (ignored.started && !ignored.timed_out && ignored.status == 0) root = *real;
  }

  const std::string own = resolved(files, session_root);
  if (within(root, own)) return root;
  for (const auto& prefix : config.allow) {
    if (within(root, resolved(files, prefix))) return root;
  }
  if (config.allow.empty()) {
    error = root + " is outside the session's root " + own + ", and config.yaml has no allow: list of the trees beyond it that may be searched";
  } else {
    std::string list;
    for (const auto& prefix : config.allow) list += (list.empty() ? "" : ", ") + prefix;
    error = root + " is outside the session's root and every prefix config.yaml's allow: gives (" + list + ")";
  }
  return std::nullopt;
}

std::string read_head(port::Files& files, const std::string& root) {
  const std::string dot_git = root + "/.git";
  const port::FileInfo info = files.stat(dot_git);
  std::string git_dir;
  if (info.directory) {
    git_dir = dot_git;
  } else if (info.regular) {
    const auto link = read_trimmed(files, dot_git, kMaxRefFile);
    constexpr std::string_view kGitDir = "gitdir: ";
    if (!link || link->compare(0, kGitDir.size(), kGitDir) != 0) return "";
    const std::string to = link->substr(kGitDir.size());
    git_dir = to.front() == '/' ? to : root + "/" + to;
  } else {
    return "";
  }
  const auto head = read_trimmed(files, git_dir + "/HEAD", kMaxRefFile);
  if (!head || head->empty()) return "";
  std::string common = git_dir;
  if (const auto shared = read_trimmed(files, git_dir + "/commondir", kMaxRefFile); shared && !shared->empty()) {
    common = resolved(files, shared->front() == '/' ? *shared : git_dir + "/" + *shared);
  }
  constexpr std::string_view kRef = "ref: ";
  if (head->compare(0, kRef.size(), kRef) != 0) return short_hash(*head);
  const std::string ref = head->substr(kRef.size());
  constexpr std::string_view kHeads = "refs/heads/";
  const std::string branch = ref.compare(0, kHeads.size(), kHeads) == 0 ? ref.substr(kHeads.size()) : ref;
  const std::string hash = ref_hash(files, git_dir, common, ref);
  return hash.empty() ? branch : branch + " " + short_hash(hash);
}

}  // namespace argus::index

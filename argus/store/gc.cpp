//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/store/gc.h"

#include <algorithm>
#include <string_view>

#include "argus/index/file_set.h"
#include "argus/store/store.h"

namespace argus::store {

namespace {

constexpr std::size_t kMaxRoot = 4096;

// The name store_directory gives: sixteen lower-case hex digits.
bool is_store_name(std::string_view name) {
  return name.size() == 16 && std::all_of(name.begin(), name.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::uint64_t bytes_under(port::Files& files, const std::string& directory) {
  std::uint64_t total = 0;
  for (const auto& entry : files.list(directory)) {
    const std::string path = directory + "/" + entry.name;
    if (entry.directory) {
      total += bytes_under(files, path);
    } else {
      total += files.stat(path).size;
    }
  }
  return total;
}

}  // namespace

GcReport collect_garbage(port::Files& files, const std::string& cache, const GcRequest& request, std::chrono::milliseconds deadline) {
  GcReport report;
  if (!request.roots.empty()) {
    for (const auto& given : request.roots) {
      // The root a command run there would use: links resolved, then the nearest .git above.
      const std::string root = index::find_root(files, files.real_path(given).value_or(given));
      const std::string directory = store_directory(cache, root);
      if (!files.stat(directory).directory) {
        report.unknown.push_back(given);
        continue;
      }
      const auto lock = files.lock(directory + "/lock", deadline);
      if (!lock) {
        report.busy.push_back(directory);
        continue;
      }
      const std::uint64_t bytes = bytes_under(files, directory);
      files.remove(directory);
      report.removed.push_back({directory, root, "forgotten on request", bytes});
    }
    return report;
  }
  std::vector<std::string> names;
  for (const auto& entry : files.list(cache)) {
    if (entry.directory && is_store_name(entry.name)) names.push_back(entry.name);
  }
  std::sort(names.begin(), names.end());
  for (const auto& name : names) {
    const std::string directory = cache + "/" + name;
    const auto lock = files.lock(directory + "/lock", deadline);
    if (!lock) {
      report.busy.push_back(directory);
      continue;
    }
    std::string root = files.read(directory + "/root", kMaxRoot + 1).value_or("");
    if (!root.empty() && root.back() == '\n') root.pop_back();
    std::string reason;
    if (root.empty() || root.size() > kMaxRoot || root.find('\n') != std::string::npos || root.front() != '/') {
      root.clear();
      reason = "it names no root";
    } else if (!files.stat(root).directory) {
      reason = "its root is gone";
    } else if (store_directory(cache, root) != directory) {
      reason = "it is not the store of " + root;
    } else if (const auto used = parse_used(files.read(directory + "/used", 32).value_or(""))) {
      if (request.now - *used > request.unused_for) reason = "unused for " + std::to_string((request.now - *used) / use_granularity) + " days";
    } else {
      files.write_atomic(directory + "/used", std::to_string(request.now) + "\n");
    }
    if (reason.empty()) {
      ++report.kept;
      continue;
    }
    const std::uint64_t bytes = bytes_under(files, directory);
    files.remove(directory);
    report.removed.push_back({directory, std::move(root), std::move(reason), bytes});
  }
  return report;
}

}  // namespace argus::store

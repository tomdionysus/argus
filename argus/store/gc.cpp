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
  // Where stores live: the flat layout 0.1.0 wrote, then each format's directory in name order.
  std::vector<std::string> parents{cache};
  {
    std::vector<std::string> formats;
    for (const auto& entry : files.list(cache)) {
      if (entry.directory && is_format_name(entry.name)) formats.push_back(entry.name);
    }
    std::sort(formats.begin(), formats.end());
    for (const auto& format : formats) parents.push_back(cache + "/" + format);
  }
  const auto remove = [&](const std::string& directory, std::string root, std::string reason) {
    const std::uint64_t bytes = bytes_under(files, directory);
    files.remove(directory);
    report.removed.push_back({directory, std::move(root), std::move(reason), bytes});
  };
  if (!request.roots.empty()) {
    for (const auto& given : request.roots) {
      // The root a command run there would use: links resolved, then the nearest .git above.
      const std::string root = index::find_root(files, files.real_path(given).value_or(given));
      const std::string name = store_name(root);
      bool found = false;
      for (const auto& parent : parents) {
        const std::string directory = parent + "/" + name;
        if (!files.stat(directory).directory) continue;
        found = true;
        const auto lock = files.lock(directory + "/lock", deadline);
        if (!lock) {
          report.busy.push_back(directory);
          continue;
        }
        remove(directory, root, "forgotten on request");
      }
      if (!found) report.unknown.push_back(given);
    }
    return report;
  }
  for (const auto& parent : parents) {
    std::vector<std::string> names;
    for (const auto& entry : files.list(parent)) {
      if (entry.directory && is_store_name(entry.name)) names.push_back(entry.name);
    }
    std::sort(names.begin(), names.end());
    for (const auto& name : names) {
      const std::string directory = parent + "/" + name;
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
      } else if (store_name(root) != name) {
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
      remove(directory, std::move(root), std::move(reason));
    }
  }
  // An older format's directory with nothing left in it goes; no server of this release uses it.
  for (std::size_t p = 1; p < parents.size(); ++p) {
    const std::string& parent = parents[p];
    if (parent == cache + "/" + format_name() || !files.list(parent).empty()) continue;
    files.remove(parent);
    report.formats.push_back(parent);
  }
  return report;
}

}  // namespace argus::store

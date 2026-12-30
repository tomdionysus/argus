//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The store of one root: a directory of immutable segments and a manifest naming the live ones,
// oldest first. A writer takes the directory's advisory lock, writes a new segment and renames a
// new manifest into place, so a reader sees the old state or the new and never a half-written
// one. A newer segment's entry for a path replaces an older one's; a `deleted` entry removes it.
//
//   <directory>/manifest       "argus-manifest 1\nstructure <n>\ngeneration <n>\nsegment <name>\n..."
//   <directory>/<16 hex>.seg   the segments, named by the generation that wrote them
//   <directory>/root           the root's path, for status and gc
//   <directory>/used           the wall second it was last used, to within a day, for gc
//   <directory>/lock           the writers' lock
//   <directory>/build          the builders' lock, held for the parse of a large build
//
// A store in another format, of another structure version (`core::structure_version`), or one
// that does not parse, reads as empty and is replaced whole by the next publish: nothing migrates.
//
// Thread safety: none; one caller at a time. Waits: publish and compact wait for the lock for at
// most the given deadline.

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "argus/port/files.h"
#include "argus/store/segment.h"

namespace argus::store {

inline constexpr std::uint32_t manifest_version = 1;
inline constexpr std::int64_t use_granularity = 86400;  // seconds between a store's use stamps

// The wall second a `used` file names, or nothing if it does not read as one.
std::optional<std::int64_t> parse_used(std::string_view bytes);

struct Manifest {
  std::uint64_t generation = 0;
  std::vector<std::string> segments;  // oldest first
};

// Nothing if the bytes are not a manifest of this version, with the reason in error.
std::optional<Manifest> parse_manifest(std::string_view bytes, std::string& error);
std::string format_manifest(const Manifest& manifest);

// The store directory for a root under the cache directory: <cache>/<format>/<store name>. Each
// format keeps its own stores, so servers of two versions on one tree do not rebuild each other's.
std::string store_directory(const std::string& cache, const std::string& root);
// "f<manifest>.<segment>.<structure>": every version the reader checks.
std::string format_name();
// Whether a directory's name has the shape format_name gives, of any version.
bool is_format_name(std::string_view name);
// The 16 hex digits of the root's hash.
std::string store_name(const std::string& root);

// The live state of a store as one process opened it. The views it hands out stay valid for the
// life of the snapshot, whatever writers do meanwhile.
class Snapshot {
 public:
  struct Located {
    FileRecord record;
    std::size_t segment = 0;  // index into segments(), oldest first
    std::uint32_t index = 0;  // into that segment's file table
  };

  std::uint64_t generation() const { return _manifest.generation; }
  const Manifest& manifest() const { return _manifest; }
  const std::vector<SegmentReader>& segments() const { return _readers; }
  // Why the store read as empty, when it was there but could not be used.
  const std::string& discarded() const { return _discarded; }

  std::size_t file_count() const { return _files.size(); }
  // Whether an older segment still holds a file a newer one removed.
  bool holds_removed() const { return _holds_removed; }
  const Located* find(std::string_view path) const;
  // Every live file, sorted by path.
  std::vector<const Located*> files() const;
  // The live files whose text holds `trigram`, in no order: each segment's postings, less the
  // files a newer segment replaced or removed.
  std::vector<const Located*> holding(std::uint32_t trigram) const;
  // For each segment, the live file at each index of its table, or null where a newer segment
  // replaced or removed it.
  std::vector<std::vector<const Located*>> live_by_index() const;

 private:
  friend class Store;
  Manifest _manifest;
  std::vector<std::shared_ptr<const port::Mapped>> _maps;
  std::vector<SegmentReader> _readers;
  std::unordered_map<std::string_view, Located> _files;
  std::string _discarded;
  bool _holds_removed = false;
};

// The bytes of one segment holding every live file of the snapshot, with its trigrams, and no
// tombstones.
std::string merge(const Snapshot& snapshot);

enum class Outcome { published, nothing_to_do, busy };

class Store {
 public:
  Store(port::Files& files, std::string directory, std::string root) : _files(files), _directory(std::move(directory)), _root(std::move(root)) {}

  const std::string& directory() const { return _directory; }

  std::shared_ptr<const Snapshot> snapshot();

  // Under the lock, gives `build` the current snapshot; the segment it returns, if any, is
  // published as the newest. `build` sees the latest state, so the loser of a race finds the
  // work done and returns nothing.
  using Build = std::function<std::optional<std::string>(const Snapshot& current)>;
  Outcome publish(const Build& build, std::chrono::milliseconds deadline);

  // The builders' lock, which a large build holds for its parse so that one root is parsed once
  // however many servers start on it; null if another holds it past the deadline.
  std::unique_ptr<port::FileLock> lock_build(std::chrono::milliseconds deadline);

  // Stamps the store as used at `now` (wall seconds), unless it was stamped within the day.
  void note_use(std::int64_t now);

  // Folds every segment into one when there are more than `max_segments`, or when an older segment
  // still holds a removed file, and removes the files no manifest names.
  Outcome compact(std::size_t max_segments, std::chrono::milliseconds deadline);

 private:
  std::shared_ptr<const Snapshot> read_once(bool& retry);
  void replace(const Snapshot& current, std::vector<std::string> keep, std::string segment);
  std::string path_of(std::string_view name) const { return _directory + "/" + std::string(name); }

  port::Files& _files;
  std::string _directory;
  std::string _root;
  // The last snapshot opened whole, and the manifest bytes it was opened from: segments never
  // change once named, so the same manifest is the same state.
  std::shared_ptr<const Snapshot> _last;
  std::string _last_manifest;
};

}  // namespace argus::store

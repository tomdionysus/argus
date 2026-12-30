//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/indexer.h"

#include <algorithm>
#include <atomic>
#include <unordered_set>

#include "argus/core/classify.h"
#include "argus/core/text.h"
#include "argus/index/documents.h"
#include "argus/text/trigram.h"

namespace argus::index {

namespace {

constexpr std::size_t kHead = 8192;

bool same(const store::FileRecord& a, const store::FileRecord& b) {
  return a.size == b.size && a.mtime_ns == b.mtime_ns && a.inode == b.inode && a.hash == b.hash && a.kind == b.kind && a.language == b.language;
}

}  // namespace

void Indexer::examine(const std::string& root, Examined& e, std::size_t worker, bool headers_are_cpp, const IndexOptions& options) {
  const std::string path(e.record.path);
  try {
    const std::optional<std::string> bytes = _files.read(root + "/" + path, options.max_read_bytes);
    if (!bytes) return;  // gone since it was listed
    store::FileRecord& record = e.record;
    record.hash = core::content_hash(*bytes);
    record.language = core::classify(path, std::string_view(*bytes).substr(0, kHead), headers_are_cpp);
    if (core::looks_binary(*bytes)) {  // it reads the first block itself, and knows whether the file goes on
      record.kind = core::FileKind::binary;
      record.language = core::Language::none;
    } else if (record.size > options.max_parse_bytes) {
      record.kind = core::FileKind::too_large;
    } else {
      record.kind = record.language == core::Language::none ? core::FileKind::text : core::FileKind::structured;
    }
    if (record.kind != core::FileKind::binary) e.grams = text::trigrams(*bytes);
    if (record.kind == core::FileKind::structured) {
      core::Structure structure = _parse(worker, record.language, *bytes);
      e.symbols = std::move(structure.symbols);
      e.occurrences = std::move(structure.occurrences);
      e.relations = std::move(structure.relations);
    }
    if (record.kind == core::FileKind::text || record.kind == core::FileKind::structured) e.terms = term_counts(path, *bytes, e.symbols);
    e.ok = true;
  } catch (const std::exception& error) {
    _log.warning("cannot index " + path + ": " + error.what());
  }
}

IndexReport Indexer::refresh(const std::string& root, const IndexOptions& options) {
  IndexReport report;
  FileList list = _file_set.list(root, options.file_set);
  if (!list.note.empty()) _log.warning(list.note);
  if (!list.ok) {
    report.error = list.error;
    return report;
  }
  report.files = list.paths.size();
  report.from_git = list.from_git;
  const bool headers_are_cpp = std::any_of(list.paths.begin(), list.paths.end(), [](const std::string& p) { return core::is_cpp_source(p); });

  // Stat finds what may have changed; the workers read, hash and parse it, outside the lock.
  // Another writer may meanwhile do the same.
  const auto before = _store.snapshot();
  if (!before->discarded().empty()) _log.info("reindexing " + root + ": " + before->discarded());
  std::vector<Examined> work;
  std::unordered_set<std::string_view> listed;
  for (const std::string& path : list.paths) {
    const port::FileInfo info = _files.stat(root + "/" + path);
    if (!info.regular) continue;
    listed.insert(path);
    const auto* known = before->find(path);
    if (known != nullptr && known->record.size == info.size && known->record.mtime_ns == info.mtime_ns && known->record.inode == info.inode) {
      continue;
    }
    Examined e;
    e.record.path = path;
    e.record.size = info.size;
    e.record.mtime_ns = info.mtime_ns;
    e.record.inode = info.inode;
    work.push_back(std::move(e));
  }
  // A large build parses once per root, not once per server: the loser of the build lock stats
  // again under it, against what the winner published.
  std::unique_ptr<port::FileLock> building;
  if (work.size() > options.shared_build_above) {
    building = _store.lock_build(options.build_wait);
    if (building == nullptr) {
      _log.info("another builder held " + root + " for " + std::to_string(options.build_wait.count()) + " ms; parsing alongside it");
    } else {
      const auto now = _store.snapshot();
      report.built_elsewhere = std::erase_if(work, [&](const Examined& e) {
        const auto* known = now->find(e.record.path);
        return known != nullptr && known->record.size == e.record.size && known->record.mtime_ns == e.record.mtime_ns && known->record.inode == e.record.inode;
      });
    }
  }
  std::atomic<std::size_t> next{0};
  _executor.run_each([&](std::size_t worker) {
    for (std::size_t i; (i = next.fetch_add(1)) < work.size();) examine(root, work[i], worker, headers_are_cpp, options);
  });
  std::vector<Examined> candidates;
  for (auto& e : work) {
    if (e.ok) candidates.push_back(std::move(e));
  }

  report.outcome = _store.publish(
      [&](const store::Snapshot& current) -> std::optional<std::string> {
        store::SegmentWriter writer;
        report.changed = 0;
        report.removed = 0;
        for (std::size_t i = 0; i < candidates.size(); ++i) {
          const auto& record = candidates[i].record;
          const auto* known = current.find(record.path);
          if (known != nullptr && same(known->record, record)) continue;
          writer.add_file(record, candidates[i].grams, candidates[i].symbols, candidates[i].occurrences, candidates[i].relations, candidates[i].terms);
          ++report.changed;
        }
        for (const auto* located : current.files()) {
          if (listed.count(located->record.path) > 0) continue;
          store::FileRecord gone;
          gone.path = located->record.path;
          gone.kind = core::FileKind::deleted;
          writer.add_file(gone);
          ++report.removed;
        }
        if (writer.empty()) return std::nullopt;
        return writer.finish();
      },
      options.lock_deadline);
  if (report.outcome == store::Outcome::busy) {
    report.error = "another process held the store's lock for " + std::to_string(options.lock_deadline.count()) + " ms";
    return report;
  }
  if (report.outcome == store::Outcome::nothing_to_do) report.changed = report.removed = 0;
  report.ok = true;
  return report;
}

}  // namespace argus::index

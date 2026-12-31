//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/store/store.h"

#include <algorithm>
#include <cstdio>
#include <set>

#include "argus/core/text.h"
#include "argus/version.h"

namespace argus::store {

namespace {

constexpr std::string_view kHeader = "argus-manifest ";
constexpr std::size_t kMaxManifest = 1 << 20;
constexpr std::size_t kMaxSegments = 4096;
constexpr int kOpenAttempts = 3;

std::string hex16(std::uint64_t value) {
  char out[17];
  std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(value));
  return out;
}

bool segment_name(std::string_view name) {
  if (name.size() != 20 || name.substr(16) != ".seg") return false;
  return std::all_of(name.begin(), name.begin() + 16, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::optional<std::uint64_t> number(std::string_view text) {
  if (text.empty() || text.size() > 19) return std::nullopt;
  std::uint64_t value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return std::nullopt;
    value = value * 10 + static_cast<std::uint64_t>(c - '0');
  }
  return value;
}

}  // namespace

std::optional<Manifest> parse_manifest(std::string_view bytes, std::string& error) {
  const auto fail = [&](std::string why) -> std::optional<Manifest> {
    error = "manifest: " + std::move(why);
    return std::nullopt;
  };
  if (bytes.size() > kMaxManifest) return fail("too large");
  std::vector<std::string_view> lines;
  while (!bytes.empty()) {
    const auto end = std::min(bytes.find('\n'), bytes.size());
    lines.push_back(bytes.substr(0, end));
    bytes.remove_prefix(std::min(end + 1, bytes.size()));
  }
  if (lines.empty() || lines[0].substr(0, kHeader.size()) != kHeader) return fail("not a manifest");
  const auto version = number(lines[0].substr(kHeader.size()));
  if (!version || *version != manifest_version) {
    return fail("format " + std::string(lines[0].substr(kHeader.size())) + ", not " + std::to_string(manifest_version));
  }
  if (lines.size() < 2 || lines[1].substr(0, 10) != "structure ") return fail("no structure version");
  const auto structure = number(lines[1].substr(10));
  if (!structure || *structure != core::structure_version) {
    return fail("structure " + std::string(lines[1].substr(10)) + ", not " + std::to_string(core::structure_version));
  }
  if (lines.size() < 3 || lines[2].substr(0, 11) != "generation ") return fail("no generation");
  const auto generation = number(lines[2].substr(11));
  if (!generation) return fail("bad generation");
  Manifest manifest;
  manifest.generation = *generation;
  for (std::size_t i = 3; i < lines.size(); ++i) {
    if (lines[i].substr(0, 8) != "segment " || !segment_name(lines[i].substr(8))) return fail("bad line " + std::to_string(i + 1));
    if (manifest.segments.size() == kMaxSegments) return fail("too many segments");
    manifest.segments.emplace_back(lines[i].substr(8));
  }
  return manifest;
}

std::string format_manifest(const Manifest& manifest) {
  std::string out = std::string(kHeader) + std::to_string(manifest_version) + "\nstructure " + std::to_string(core::structure_version) + "\ngeneration " +
                    std::to_string(manifest.generation) + "\n";
  for (const auto& s : manifest.segments) out += "segment " + s + "\n";
  return out;
}

std::optional<std::int64_t> parse_used(std::string_view bytes) {
  if (bytes.empty() || bytes.back() != '\n' || bytes.size() > 21) return std::nullopt;
  std::int64_t value = 0;
  for (const char c : bytes.substr(0, bytes.size() - 1)) {
    if (c < '0' || c > '9') return std::nullopt;
    value = value * 10 + (c - '0');
  }
  return bytes.size() > 1 ? std::optional<std::int64_t>(value) : std::nullopt;
}

std::unique_ptr<port::FileLock> Store::lock_build(std::chrono::milliseconds deadline) {
  _files.make_directories(_directory);
  return _files.lock(path_of("build"), deadline);
}

void Store::note_use(std::int64_t now) {
  const auto stamp = parse_used(_files.read(path_of("used"), 32).value_or(""));
  if (stamp && *stamp <= now && now - *stamp < use_granularity) return;
  _files.make_directories(_directory);
  _files.write_atomic(path_of("used"), std::to_string(now) + "\n");
}

std::string store_name(const std::string& root) { return hex16(core::content_hash(root)); }

std::string format_name() {
  return "f" + std::to_string(manifest_version) + "." + std::to_string(segment_version) + "." + std::to_string(core::structure_version) + "-" +
         std::string(argus::version);
}

namespace {

// Three numbers joined by dots, nothing else.
bool three_numbers(std::string_view text) {
  std::size_t parts = 0;
  std::size_t digits = 0;
  for (std::size_t i = 0; i <= text.size(); ++i) {
    if (i == text.size() || text[i] == '.') {
      if (digits == 0) return false;
      ++parts;
      digits = 0;
    } else if (text[i] >= '0' && text[i] <= '9') {
      ++digits;
    } else {
      return false;
    }
  }
  return parts == 3;
}

}  // namespace

// `f<manifest>.<segment>.<structure>`, then `-<release>` from 0.1.9 on.
bool is_format_name(std::string_view name) {
  if (name.size() < 6 || name.front() != 'f') return false;
  name.remove_prefix(1);
  const auto dash = name.find('-');
  if (dash == std::string_view::npos) return three_numbers(name);
  return three_numbers(name.substr(0, dash)) && three_numbers(name.substr(dash + 1));
}

std::string store_directory(const std::string& cache, const std::string& root) { return cache + "/" + format_name() + "/" + store_name(root); }

const Snapshot::Located* Snapshot::find(std::string_view path) const {
  const auto it = _files.find(path);
  return it == _files.end() ? nullptr : &it->second;
}

std::vector<const Snapshot::Located*> Snapshot::files() const {
  std::vector<const Located*> out;
  out.reserve(_files.size());
  for (const auto& [path, located] : _files) out.push_back(&located);
  std::sort(out.begin(), out.end(), [](const Located* a, const Located* b) { return a->record.path < b->record.path; });
  return out;
}

std::vector<std::vector<const Snapshot::Located*>> Snapshot::live_by_index() const {
  std::vector<std::vector<const Located*>> out(_readers.size());
  for (std::size_t s = 0; s < _readers.size(); ++s) out[s].assign(_readers[s].file_count(), nullptr);
  for (const auto& [path, located] : _files) out[located.segment][located.index] = &located;
  return out;
}

std::vector<const Snapshot::Located*> Snapshot::holding(std::uint32_t trigram) const {
  std::vector<const Located*> out;
  for (std::size_t s = 0; s < _readers.size(); ++s) {
    for (const std::uint32_t f : _readers[s].postings(trigram)) {
      const Located* located = find(_readers[s].file(f).path);
      if (located != nullptr && located->segment == s && located->index == f) out.push_back(located);
    }
  }
  return out;
}

std::string merge(const Snapshot& snapshot) {
  const auto live = snapshot.live_by_index();
  std::unordered_map<const Snapshot::Located*, std::vector<std::uint32_t>> grams;
  for (std::size_t s = 0; s < live.size(); ++s) {
    snapshot.segments()[s].for_each_posting([&](std::uint32_t t, std::uint32_t f) {
      if (live[s][f] != nullptr) grams[live[s][f]].push_back(t);  // ascending: runs come trigram by trigram
    });
  }
  std::unordered_map<const Snapshot::Located*, std::vector<core::Occurrence>> uses;
  for (std::size_t s = 0; s < live.size(); ++s) {
    snapshot.segments()[s].for_each_reference([&](std::string_view name, const Reference& r) {
      if (live[s][r.file] != nullptr) uses[live[s][r.file]].push_back(core::Occurrence{std::string(name), r.line, -1, r.role, r.form, std::string(r.via)});
    });
  }
  std::vector<std::vector<std::vector<core::TermCount>>> terms(live.size());
  for (std::size_t s = 0; s < live.size(); ++s) terms[s] = snapshot.segments()[s].terms_by_file();
  SegmentWriter writer;
  for (const auto* f : snapshot.files()) {
    const auto it = grams.find(f);
    const auto used = uses.find(f);
    writer.add_file(f->record, it == grams.end() ? std::vector<std::uint32_t>{} : std::move(it->second), snapshot.segments()[f->segment].file_symbols(f->index),
                    used == uses.end() ? std::vector<core::Occurrence>{} : used->second, snapshot.segments()[f->segment].file_relations(f->index),
                    terms[f->segment][f->index]);
  }
  return writer.finish();
}

std::shared_ptr<const Snapshot> Store::snapshot() {
  std::shared_ptr<const Snapshot> result;
  for (int attempt = 0; attempt < kOpenAttempts; ++attempt) {
    bool retry = false;
    result = read_once(retry);
    if (!retry) break;  // a segment vanished between the manifest and its map: a compaction ran
  }
  return result;
}

std::shared_ptr<const Snapshot> Store::read_once(bool& retry) {
  auto snapshot = std::make_shared<Snapshot>();
  const auto discard = [&](std::string why) {
    auto empty = std::make_shared<Snapshot>();
    empty->_discarded = std::move(why);
    return empty;
  };
  const auto bytes = _files.read(path_of("manifest"), kMaxManifest + 1);
  if (!bytes) return snapshot;
  if (_last && *bytes == _last_manifest) return _last;
  std::string error;
  auto manifest = parse_manifest(*bytes, error);
  if (!manifest) return discard(error);
  snapshot->_manifest = std::move(*manifest);
  for (const auto& name : snapshot->_manifest.segments) {
    auto mapped = _files.map(path_of(name));
    if (!mapped) {
      retry = true;
      return discard("segment " + name + " is missing");
    }
    auto reader = SegmentReader::parse(mapped->bytes(), error);
    if (!reader) return discard("segment " + name + ": " + error);
    snapshot->_maps.push_back(std::move(mapped));
    snapshot->_readers.push_back(*reader);
  }
  for (std::size_t s = 0; s < snapshot->_readers.size(); ++s) {
    const SegmentReader& reader = snapshot->_readers[s];
    for (std::size_t i = 0; i < reader.file_count(); ++i) {
      const FileRecord record = reader.file(i);
      if (record.kind == core::FileKind::deleted) {
        if (s > 0) snapshot->_holds_removed = true;
        snapshot->_files.erase(record.path);
      } else {
        snapshot->_files.insert_or_assign(record.path, Snapshot::Located{record, s, static_cast<std::uint32_t>(i)});
      }
    }
  }
  _last = snapshot;
  _last_manifest = *bytes;
  return snapshot;
}

Outcome Store::publish(const Build& build, std::chrono::milliseconds deadline) {
  if (!_files.stat(_directory).directory) _files.make_directories(_directory);
  const auto lock = _files.lock(path_of("lock"), deadline);
  if (!lock) return Outcome::busy;
  const auto current = snapshot();
  auto segment = build(*current);
  if (!segment) return Outcome::nothing_to_do;
  std::vector<std::string> keep;
  if (current->discarded().empty()) keep = current->manifest().segments;
  replace(*current, std::move(keep), std::move(*segment));
  if (!current->discarded().empty()) {
    // Nothing of the old store is named any more; take its files away now rather than at gc.
    for (const auto& entry : _files.list(_directory)) {
      if (segment_name(entry.name) && entry.name != hex16(current->generation() + 1) + ".seg") _files.remove(path_of(entry.name));
    }
  }
  return Outcome::published;
}

Outcome Store::compact(std::size_t max_segments, std::chrono::milliseconds deadline) {
  if (!_files.stat(_directory).directory) return Outcome::nothing_to_do;
  const auto lock = _files.lock(path_of("lock"), deadline);
  if (!lock) return Outcome::busy;
  const auto current = snapshot();
  Outcome outcome = Outcome::nothing_to_do;
  if (current->discarded().empty() && (current->segments().size() > max_segments || current->holds_removed())) {
    replace(*current, {}, merge(*current));
    outcome = Outcome::published;
  }
  const auto live = snapshot();
  const std::set<std::string> named(live->manifest().segments.begin(), live->manifest().segments.end());
  for (const auto& entry : _files.list(_directory)) {
    if (segment_name(entry.name) && named.count(entry.name) == 0 && live->discarded().empty()) _files.remove(path_of(entry.name));
  }
  return outcome;
}

void Store::replace(const Snapshot& current, std::vector<std::string> keep, std::string segment) {
  Manifest next;
  next.generation = current.generation() + 1;
  const std::string name = hex16(next.generation) + ".seg";
  _files.write_atomic(path_of(name), segment);
  next.segments = std::move(keep);
  next.segments.push_back(name);
  if (_files.read(path_of("root"), _root.size() + 2).value_or("") != _root + "\n") _files.write_atomic(path_of("root"), _root + "\n");
  _files.write_atomic(path_of("manifest"), format_manifest(next));
}

}  // namespace argus::store

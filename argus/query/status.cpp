//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/status.h"

#include <map>
#include <vector>

namespace argus::query {

namespace {

std::string size_text(std::uint64_t bytes) {
  if (bytes < 1024) return std::to_string(bytes) + " B";
  if (bytes < 1024 * 1024) return std::to_string(bytes / 1024) + " KiB";
  const std::uint64_t tenths = bytes * 10 / (1024 * 1024);
  return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " MiB";
}

void listing(std::string& out, const char* title, const std::vector<const store::Snapshot::Located*>& files, std::size_t limit, bool sizes) {
  if (files.empty()) return;
  out += title;
  out += ":\n";
  for (std::size_t i = 0; i < files.size() && i < limit; ++i) {
    out += "  " + std::string(files[i]->record.path);
    if (sizes) out += " (" + size_text(files[i]->record.size) + ")";
    out += "\n";
  }
  if (files.size() > limit) out += "  ... " + std::to_string(files.size() - limit) + " more\n";
}

}  // namespace

std::string status(const StatusInput& input) {
  const store::Snapshot& snapshot = *input.snapshot;
  std::string out = "root: " + input.root + "\n";
  out += "store: " + input.store_directory + ", generation " + std::to_string(snapshot.generation()) + ", " + std::to_string(snapshot.segments().size()) +
         (snapshot.segments().size() == 1 ? " segment\n" : " segments\n");
  if (!snapshot.discarded().empty()) out += "store unreadable, to be rebuilt: " + snapshot.discarded() + "\n";

  std::map<core::FileKind, std::size_t> kinds;
  std::map<core::Language, std::size_t> languages;
  std::vector<const store::Snapshot::Located*> binary;
  std::vector<const store::Snapshot::Located*> large;
  for (const auto* f : snapshot.files()) {
    ++kinds[f->record.kind];
    if (f->record.language != core::Language::none) ++languages[f->record.language];
    if (f->record.kind == core::FileKind::binary) binary.push_back(f);
    if (f->record.kind == core::FileKind::too_large) large.push_back(f);
  }
  out += "files: " + std::to_string(snapshot.file_count());
  const char* separator = ": ";
  for (const auto& [kind, count] : kinds) {
    out += separator + std::to_string(count) + " " + std::string(core::file_kind_name(kind));
    separator = ", ";
  }
  out += "\n";
  if (!languages.empty()) {
    out += "languages:";
    separator = " ";
    for (const auto& [language, count] : languages) {
      out += separator + std::string(core::language_name(language)) + " " + std::to_string(count);
      separator = ", ";
    }
    out += "\n";
  }
  // Each segment's tables count only the files it still holds live.
  std::size_t definitions = 0;
  std::size_t uses = 0;
  std::size_t calls = 0;
  const auto live = snapshot.live_by_index();
  for (std::size_t k = 0; k < snapshot.segments().size(); ++k) {
    const store::SegmentReader& segment = snapshot.segments()[k];
    const auto held = [&](std::uint32_t file) { return file < live[k].size() && live[k][file] != nullptr; };
    for (std::uint32_t f = 0; f < live[k].size(); ++f) {
      if (!held(f)) continue;
      const auto [first, last] = segment.symbols_of(f);
      definitions += last - first;
    }
    segment.for_each_reference([&](std::string_view, const store::Reference& r) {
      if (!held(r.file)) return;
      ++uses;
      if (r.role == core::OccurrenceRole::call) ++calls;
    });
  }
  if (definitions > 0 || uses > 0) {
    out += "structure: " + std::to_string(definitions) + (definitions == 1 ? " definition, " : " definitions, ") + std::to_string(uses) +
           (uses == 1 ? " use of names (" : " uses of names (") + std::to_string(calls) + (calls == 1 ? " call)\n" : " calls)\n");
  }
  if (input.refresh != nullptr) {
    const index::IndexReport& r = *input.refresh;
    if (r.ok) {
      out += "refresh: " + std::to_string(r.files) + " files in the set, " + std::to_string(r.changed) + " indexed" +
             (r.built_elsewhere > 0 ? " (" + std::to_string(r.built_elsewhere) + " by another process meanwhile)" : std::string()) + ", " +
             std::to_string(r.removed) + " removed" + (r.from_git ? ", listed by git\n" : ", listed by walking the tree\n");
    } else {
      out += "refresh failed: " + r.error + "\n";
    }
  }
  listing(out, "left out, binary", binary, input.listed, false);
  listing(out, "searched as text, too large to parse", large, input.listed, true);
  return out;
}

}  // namespace argus::query

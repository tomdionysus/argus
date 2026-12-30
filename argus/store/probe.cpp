//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/store/probe.h"

#include <cstring>
#include <string>

#include "argus/core/text.h"
#include "argus/store/segment.h"
#include "argus/store/store.h"

namespace argus::store {

unsigned long long probe(std::string_view bytes, bool reseal) {
  std::string owned(bytes);
  if (reseal && owned.size() >= 24) {
    const std::uint64_t sum = core::content_hash(std::string_view(owned).substr(24));
    std::memcpy(owned.data() + 16, &sum, sizeof sum);
  }
  unsigned long long seen = 0;
  std::string error;
  if (const auto reader = SegmentReader::parse(owned, error)) {
    for (std::size_t i = 0; i < reader->file_count(); ++i) {
      const FileRecord r = reader->file(i);
      for (char c : r.path) seen += static_cast<unsigned char>(c);
      seen += r.size + r.inode + r.hash + static_cast<unsigned long long>(r.mtime_ns) + static_cast<unsigned>(r.kind) + static_cast<unsigned>(r.language);
    }
    reader->for_each_posting([&](std::uint32_t t, std::uint32_t file) { seen += t ^ file; });
    for (const std::uint32_t t : {0u, 0x616263u, 0xffffffu}) seen += reader->postings(t).size();
    for (std::size_t i = 0; i < reader->symbol_count(); ++i) {
      const SymbolRecord r = reader->symbol(i);
      seen += r.file + r.name.size() + r.qualified.size() + r.signature.size() + r.span.last_line + r.doc.last_line + static_cast<unsigned>(r.kind);
    }
    for (std::size_t f = 0; f < reader->file_count(); ++f) seen += reader->file_symbols(f).size();
    for (const std::string_view name : {"", "a", "open", "Z"}) seen += reader->named(name, true).size() + reader->named(name, false).size();
    reader->for_each_reference([&](std::string_view name, const Reference& r) {
      seen += name.size() + r.file + r.line + static_cast<unsigned>(r.role) + static_cast<unsigned>(r.form) + r.via.size();
    });
    for (const std::string_view name : {"", "a", "open", "Z"}) seen += reader->references(name).size();
    for (std::size_t i = 0; i < reader->relation_count(); ++i) {
      const RelationRecord r = reader->relation(i);
      seen += r.file + r.target.size() + r.line + static_cast<unsigned>(r.kind) + static_cast<unsigned long long>(r.from + 1);
      if (r.from >= 0) seen += reader->symbol(static_cast<std::size_t>(r.from)).name.size();
    }
    for (std::size_t f = 0; f <= reader->file_count(); ++f) {
      for (const core::Relation& r : reader->file_relations(f)) seen += r.target.size() + static_cast<unsigned long long>(r.from + 1);
    }
    reader->for_each_term([&](std::string_view term, const TermPosting& p) { seen += term.size() + p.document + p.count; });
    for (const std::string_view term : {"", "a", "open", "retry"}) seen += reader->term_postings(term).size();
    for (std::size_t d = 0; d <= reader->document_count(); ++d) seen += reader->document_length(d);
    for (const auto& terms : reader->terms_by_file()) seen += terms.size();
  }
  if (const auto manifest = parse_manifest(bytes, error)) {
    seen += manifest->generation;
    for (const auto& s : manifest->segments) seen += s.size();
  }
  return seen + error.size();
}

}  // namespace argus::store

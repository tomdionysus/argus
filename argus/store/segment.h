//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// A segment: one immutable file of the store. A header, a table of sections, and the sections;
// format version `segment_version`. Every integer is little-endian. The reader is a parser of untrusted bytes:
// it checks every offset and length against the bytes it was given and refuses what it does not
// understand, and the views it hands out point into those bytes.
//
//   header   magic "ARGUSIDX" (8), version u32, section count u32, checksum u64 (of all after
//            the header)
//   table    per section: id u32, reserved u32, offset u64, length u64
//   strings  section 1: the bytes every string view points into
//   files    section 2: per file 48 bytes: path offset u32, path length u32, size u64,
//            mtime_ns i64, inode u64, content hash u64, kind u8, language u8, 6 reserved;
//            sorted by path, each path once
//   trigrams section 3: per trigram 12 bytes: trigram u32, first posting u32, count u32;
//            ascending by trigram, each once, each count at least 1
//   postings section 4: u32 file indices into this segment's file table, ascending within
//            each trigram's run
//   symbols  section 5: per symbol 52 bytes: file u32, parent u32 (a symbol index earlier in the
//            same file, or all ones), name offset u32, name length u32, qualified offset u32,
//            qualified length u32, signature offset u32, signature length u32, first line u32,
//            last line u32, doc first line u32, doc last line u32, kind u8, 3 reserved; sorted
//            by file, each file's in the order the parser gave
//   names    section 6: u32 symbol indices, each symbol once, ordered by name with ASCII case
//            folded, then by name, then by index
//   references section 7: per distinct referenced name 16 bytes: name offset u32, name length
//            u32, run offset u32 (into section 8), count u32; ordered by name with ASCII case
//            folded, then by name, each name once, each count at least 1
//   runs     section 8: each name's run of references, from its offset to the next name's (the
//            last to the end), in file then line order: per reference a varint (LEB128) file
//            delta from the one before (the first from 0), then a varint of the line's delta
//            from the one before in the same file (the first in a file from 0) shifted left
//            four, over the form (core::OccurrenceForm) shifted left one, over a low bit set for
//            a call; then, for a form reached through something (qualified, member, pointed,
//            typed), a varint index into section 10; so each reference is at least two bytes.
//            Within a file they are in line order, then a reference before a call, then by form
//            and via
//   relations section 9: per relation 24 bytes: file u32, from u32 (a symbol index of the same
//            file, or all ones), target offset u32, target length u32, line u32, kind u8, 3
//            reserved; sorted by file, each file's in line order
//   vias     section 10: per distinct via 8 bytes: offset u32, length u32 (at least 1); ordered
//            by its bytes, each once
//   terms    section 11: per distinct term 16 bytes: offset u32, length u32 (at least 1), run
//            offset u32 (into section 12), count u32 (at least 1); ordered by its bytes, each
//            once
//   term runs section 12: each term's run of postings, from its offset to the next term's (the
//            last to the end), ascending by document: per posting a varint of the document's
//            delta from the one before (the first from 0, the rest at least 1), then a varint
//            of the term's weighted count there (at least 1). A document is a definition or a
//            file's text outside every definition: a symbol's index, or the symbol count plus a
//            file's index
//   lengths  section 13: per document a u32, the sum of its terms' counts; as many as there are
//            symbols and files
//
// Every section above must be present, even when empty. Sections the reader does not know are
// skipped, so a later minor addition reads in an older binary; a new version number is what
// breaks compatibility. The postings are checked when they are read, not when the segment is
// parsed, so that opening a store does not walk the whole index; the symbols, far fewer, are
// checked when it is parsed. A reference run, like the postings, is checked as it is read, and so
// is a term's; the relations and the vias, few, when it is parsed.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "argus/core/model.h"

namespace argus::store {

// Raised whenever what is indexed changes, not only the layout, so that an older store is rebuilt.
inline constexpr std::uint32_t segment_version = 1;

enum class Section : std::uint32_t {
  strings = 1,
  files = 2,
  trigrams = 3,
  postings = 4,
  symbols = 5,
  names = 6,
  references = 7,
  runs = 8,
  relations = 9,
  vias = 10,
  terms = 11,
  term_runs = 12,
  lengths = 13
};
inline constexpr std::uint32_t kSections = 13;

struct FileRecord {
  std::string_view path;  // relative to the root, '/'-separated
  std::uint64_t size = 0;
  std::int64_t mtime_ns = 0;
  std::uint64_t inode = 0;
  std::uint64_t hash = 0;
  core::FileKind kind = core::FileKind::text;
  core::Language language = core::Language::none;
};

struct SymbolRecord {
  std::uint32_t file = 0;  // index into this segment's file table
  std::string_view name;
  std::string_view qualified;
  std::string_view signature;
  core::SymbolKind kind = core::SymbolKind::function;
  core::Span span;
  core::Span doc;
  std::int64_t parent = -1;  // index into this segment's symbol table, or -1
};

// A use of a name in a file of the segment: a reference or a call, how the name was written, and
// what it was reached through where the form has one.
struct Reference {
  std::uint32_t file = 0;
  std::uint32_t line = 0;
  core::OccurrenceRole role = core::OccurrenceRole::reference;
  core::OccurrenceForm form = core::OccurrenceForm::bare;
  std::string_view via = {};
};

// An edge from a file of the segment: an include or import, or a base or implemented interface of
// the type `from`.
struct RelationRecord {
  std::uint32_t file = 0;
  core::RelationKind kind = core::RelationKind::include;
  std::string_view target;
  std::int64_t from = -1;  // index into this segment's symbol table, or -1
  std::uint32_t line = 0;
};

// A term's weighted count in a document of the segment.
struct TermPosting {
  std::uint32_t document = 0;
  std::uint32_t count = 0;
};

class SegmentWriter {
 public:
  // Adding a path twice keeps the last. `trigrams` are the file's distinct trigrams, ascending
  // (text::trigrams), empty for a file whose text is not indexed. `symbols` are its structure,
  // each parent an index into the same list.
  // Occurrences keep their name, line, role, form and via; a definition's, which the symbols hold,
  // is dropped. A form reached through something with no via is kept as unknown; a via on a form
  // that has none is dropped.
  // A relation with no target or line, or from a symbol not kept, is dropped.
  // `terms` are the file's terms by definition (text::terms over its bytes). One with no term or
  // no count is dropped; one of a symbol not kept counts for the file's own text; the counts of a
  // term given twice for a definition are added.
  void add_file(const FileRecord& file, std::vector<std::uint32_t> trigrams = {}, std::vector<core::Symbol> symbols = {},
                const std::vector<core::Occurrence>& occurrences = {}, const std::vector<core::Relation>& relations = {},
                const std::vector<core::TermCount>& terms = {});
  bool empty() const { return _files.empty(); }
  std::size_t file_count() const { return _files.size(); }
  std::string finish() const;

 private:
  struct Use {
    std::uint32_t name = 0;  // index into the file's names
    std::uint32_t line = 0;
    std::uint32_t via = 0;  // index into the file's vias, for a form that has one
    core::OccurrenceRole role = core::OccurrenceRole::reference;
    core::OccurrenceForm form = core::OccurrenceForm::bare;
  };
  struct Owned {
    std::string path;
    FileRecord record;
    std::vector<std::uint32_t> trigrams;
    std::vector<core::Symbol> symbols;
    std::vector<std::string> names;  // the file's distinct referenced names
    std::vector<std::string> vias;   // and its distinct vias
    std::vector<Use> uses;
    std::vector<core::Relation> relations;  // in line order, `from` an index into `symbols`
    std::vector<core::TermCount> terms;     // by term then symbol, each pair once
  };
  std::vector<Owned> _files;
  std::unordered_map<std::string, std::size_t> _by_path;
};

class SegmentReader {
 public:
  // Parses `bytes`, which must outlive the reader. Nothing on failure, with the reason in error.
  static std::optional<SegmentReader> parse(std::string_view bytes, std::string& error);

  std::size_t file_count() const { return _file_count; }
  FileRecord file(std::size_t index) const;

  std::size_t trigram_count() const { return _trigram_count; }
  // The file indices holding `trigram`, ascending; an entry out of bounds or out of order ends
  // the list there.
  std::vector<std::uint32_t> postings(std::uint32_t trigram) const;
  std::size_t symbol_count() const { return _symbol_count; }
  SymbolRecord symbol(std::size_t index) const;
  // The symbols of file `file`: [first, last) in the symbol table, in the parser's order.
  std::pair<std::size_t, std::size_t> symbols_of(std::size_t file) const;
  // The same, as the parser gave them, each parent an index into the list.
  std::vector<core::Symbol> file_symbols(std::size_t file) const;
  // The symbols named `name`, or whose name begins with it, ignoring ASCII case; in name order.
  std::vector<std::uint32_t> named(std::string_view name, bool prefix) const;

  std::size_t reference_name_count() const { return _reference_count; }
  // The references to exactly `name`, in file then line order; a run that breaks its bounds or its
  // order ends there.
  std::vector<Reference> references(std::string_view name) const;
  // Calls `visit(name, reference)` for every reference, name by name in the table's order.
  template <typename Visit>
  void for_each_reference(Visit&& visit) const {
    for (std::size_t k = 0; k < _reference_count; ++k) {
      const std::string_view name = reference_name(k);
      for (const Reference& r : reference_run(k)) visit(name, r);
    }
  }

  std::size_t relation_count() const { return _relation_count; }
  RelationRecord relation(std::size_t index) const;
  // The relations of file `file`, as the parser gave them, each `from` an index into its symbols.
  std::vector<core::Relation> file_relations(std::size_t file) const;

  std::size_t term_count() const { return _term_count; }
  // The definitions, then the files: a symbol's index, or the symbol count plus a file's index.
  std::size_t document_count() const { return _symbol_count + _file_count; }
  // The sum of the document's terms' counts; 0 for one with no text of its own.
  std::uint32_t document_length(std::size_t document) const;
  // The documents holding exactly `term`, ascending; a run that breaks its bounds or its order
  // ends there.
  std::vector<TermPosting> term_postings(std::string_view term) const;
  // Calls `visit(term, posting)` for every posting, term by term in byte order.
  template <typename Visit>
  void for_each_term(Visit&& visit) const {
    for (std::size_t k = 0; k < _term_count; ++k) {
      const std::string_view term = term_text(k);
      for (const TermPosting& p : term_run(k)) visit(term, p);
    }
  }
  // The terms of file `file` as the writer takes them, each symbol an index into its symbols. It
  // walks every run: for compaction, not for a query.
  std::vector<std::vector<core::TermCount>> terms_by_file() const;

  // Calls `visit(trigram, file index)` for every posting, trigram by trigram.
  template <typename Visit>
  void for_each_posting(Visit&& visit) const {
    for (std::size_t i = 0; i < _trigram_count; ++i) {
      const std::uint32_t t = entry(i, 0);
      for (const std::uint32_t f : run(i)) visit(t, f);
    }
  }

 private:
  std::uint32_t entry(std::size_t index, std::size_t field) const;
  std::vector<std::uint32_t> run(std::size_t index) const;
  bool check_symbols(std::string& error);
  std::uint32_t symbol_field(std::size_t index, std::size_t offset) const;
  std::string_view symbol_string(std::size_t index, std::size_t offset) const;
  std::string_view name_at(std::size_t position) const;
  bool check_references(std::string& error);
  std::uint32_t reference_field(std::size_t index, std::size_t field) const;
  std::string_view reference_name(std::size_t index) const;
  std::vector<Reference> reference_run(std::size_t index) const;
  bool check_relations(std::string& error);
  bool check_vias(std::string& error);
  std::string_view via(std::size_t index) const;
  std::uint32_t relation_field(std::size_t index, std::size_t offset) const;
  bool check_terms(std::string& error);
  std::uint32_t term_field(std::size_t index, std::size_t field) const;
  std::string_view term_text(std::size_t index) const;
  std::vector<TermPosting> term_run(std::size_t index) const;

  std::string_view _strings;
  std::string_view _files;
  std::string_view _trigrams;
  std::string_view _postings;
  std::string_view _symbols;
  std::string_view _names;
  std::string_view _references;
  std::string_view _runs;
  std::string_view _relations;
  std::string_view _vias;
  std::string_view _terms;
  std::string_view _term_runs;
  std::string_view _lengths;
  std::size_t _file_count = 0;
  std::size_t _trigram_count = 0;
  std::size_t _symbol_count = 0;
  std::size_t _reference_count = 0;
  std::size_t _relation_count = 0;
  std::size_t _via_count = 0;
  std::size_t _term_count = 0;
};

}  // namespace argus::store

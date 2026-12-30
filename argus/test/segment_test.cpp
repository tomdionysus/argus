//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/store/segment.h"

#include <gtest/gtest.h>

#include <cstring>

#include "argus/core/text.h"
#include "argus/store/probe.h"
#include "argus/text/trigram.h"

namespace argus::store {
namespace {

FileRecord record(std::string_view path, std::uint64_t size, core::FileKind kind = core::FileKind::text) {
  FileRecord r;
  r.path = path;
  r.size = size;
  r.mtime_ns = -5;
  r.inode = 77;
  r.hash = 0xfeedfacecafebeefULL;
  r.kind = kind;
  r.language = core::Language::rust;
  return r;
}

std::string two_files() {
  SegmentWriter writer;
  writer.add_file(record("src/b.rs", 2));
  writer.add_file(record("src/a.rs", 1));
  writer.add_file(record("logo.png", 9, core::FileKind::binary));
  return writer.finish();
}

TEST(Segment, RoundTripsSortedByPath) {
  const std::string bytes = two_files();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  ASSERT_EQ(reader->file_count(), 3u);
  EXPECT_EQ(reader->file(0).path, "logo.png");
  EXPECT_EQ(reader->file(0).kind, core::FileKind::binary);
  EXPECT_EQ(reader->file(1).path, "src/a.rs");
  const FileRecord b = reader->file(2);
  EXPECT_EQ(b.path, "src/b.rs");
  EXPECT_EQ(b.size, 2u);
  EXPECT_EQ(b.mtime_ns, -5);
  EXPECT_EQ(b.inode, 77u);
  EXPECT_EQ(b.hash, 0xfeedfacecafebeefULL);
  EXPECT_EQ(b.language, core::Language::rust);
}

TEST(Segment, AddingAPathTwiceKeepsTheLast) {
  SegmentWriter writer;
  writer.add_file(record("a", 1));
  writer.add_file(record("a", 2, core::FileKind::deleted));
  EXPECT_EQ(writer.file_count(), 1u);
  const std::string bytes = writer.finish();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  ASSERT_EQ(reader->file_count(), 1u);
  EXPECT_EQ(reader->file(0).kind, core::FileKind::deleted);
}

TEST(Segment, AnEmptySegmentReads) {
  const std::string bytes = SegmentWriter{}.finish();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(reader->file_count(), 0u);
}

TEST(Segment, RefusesWhatIsNotASegment) {
  std::string error;
  EXPECT_FALSE(SegmentReader::parse("", error));
  EXPECT_FALSE(SegmentReader::parse("CODESCA", error));
  EXPECT_EQ(error, "not a segment");
  EXPECT_FALSE(SegmentReader::parse("NOTASEGMENT-------------------", error));
}

TEST(Segment, RefusesAnotherVersion) {
  std::string bytes = two_files();
  const std::uint32_t version = segment_version + 1;
  std::memcpy(bytes.data() + 8, &version, sizeof version);
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(bytes, error));
  EXPECT_EQ(error, "segment version " + std::to_string(version) + ", not " + std::to_string(segment_version));
  const std::uint32_t older = segment_version - 1;
  std::memcpy(bytes.data() + 8, &older, sizeof older);
  EXPECT_FALSE(SegmentReader::parse(bytes, error));
}

TEST(Segment, RefusesAnyChangedByte) {
  const std::string good = two_files();
  for (std::size_t i = 24; i < good.size(); ++i) {
    std::string bad = good;
    bad[i] = static_cast<char>(bad[i] ^ 0x40);
    std::string error;
    EXPECT_FALSE(SegmentReader::parse(bad, error)) << "byte " << i;
  }
}

TEST(Segment, RefusesEveryTruncation) {
  const std::string good = two_files();
  for (std::size_t n = 0; n < good.size(); ++n) {
    std::string error;
    EXPECT_FALSE(SegmentReader::parse(std::string_view(good).substr(0, n), error)) << "length " << n;
  }
}

// A forged segment carries a correct checksum, so the bounds checks behind it are what refuse it.
template <typename T>
std::string forge(std::string bytes, std::size_t at, T value) {
  std::memcpy(bytes.data() + at, &value, sizeof value);
  const std::uint64_t sum = core::content_hash(std::string_view(bytes).substr(24));
  std::memcpy(bytes.data() + 16, &sum, sizeof sum);
  return bytes;
}

// Section 0 is strings and section 1 the file table; their entries start at 24 and 48.
constexpr std::size_t kFilesTable = 48;
std::size_t files_offset(const std::string& bytes) {
  std::uint64_t offset;
  std::memcpy(&offset, bytes.data() + kFilesTable + 8, sizeof offset);
  return offset;
}

TEST(Segment, RefusesForgedBounds) {
  const std::string good = two_files();
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, 12, 1000), error));
  EXPECT_EQ(error, "section table out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, kFilesTable + 8, ~std::uint64_t{0}), error));
  EXPECT_EQ(error, "section 2 out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, kFilesTable + 16, ~std::uint64_t{0} - 10), error));
  EXPECT_EQ(error, "section 2 out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, kFilesTable + 16, 47), error));
  EXPECT_EQ(error, "file table is not whole records");
  const std::size_t first = files_offset(good);
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, first + 4, 0xffffffffu), error));
  EXPECT_EQ(error, "file 0 has its path out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, first + 4, 0), error));
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint8_t>(good, first + 40, 99), error));
  EXPECT_EQ(error, "file 0 has an unknown kind or language");
  // Point file 1 at file 0's path: the table is then not strictly sorted.
  std::uint32_t path0[2];
  std::memcpy(path0, good.data() + first, sizeof path0);
  std::string same = forge<std::uint32_t>(good, first + 48, path0[0]);
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(same, first + 52, path0[1]), error));
  EXPECT_EQ(error, "file table is not sorted");
}

// The segment with one more section, of id `id` and contents `data`, added to its table and resealed.
std::string with_section(const std::string& good, std::uint32_t id, std::string_view data) {
  std::uint32_t count;
  std::memcpy(&count, good.data() + 12, sizeof count);
  const std::size_t table_end = 24 + 24 * std::size_t{count};
  std::string out = good.substr(0, 24);
  const std::uint32_t more = count + 1;
  std::memcpy(out.data() + 12, &more, sizeof more);
  for (std::size_t i = 0; i < count; ++i) {
    std::string entry = good.substr(24 + 24 * i, 24);
    std::uint64_t offset;
    std::memcpy(&offset, entry.data() + 8, sizeof offset);
    offset += 24;
    std::memcpy(entry.data() + 8, &offset, sizeof offset);
    out += entry;
  }
  std::string entry(24, '\0');
  const std::uint64_t offset = good.size() + 24;
  const std::uint64_t length = data.size();
  std::memcpy(entry.data(), &id, sizeof id);
  std::memcpy(entry.data() + 8, &offset, sizeof offset);
  std::memcpy(entry.data() + 16, &length, sizeof length);
  out += entry;
  out += good.substr(table_end);
  out += data;
  const std::uint64_t sum = core::content_hash(std::string_view(out).substr(24));
  std::memcpy(out.data() + 16, &sum, sizeof sum);
  return out;
}

TEST(Segment, SkipsSectionsItDoesNotKnow) {
  std::string error;
  const std::string bytes = with_section(two_files(), 999, "from a later minor version");
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(reader->file_count(), 3u);
  EXPECT_EQ(reader->file(1).path, "src/a.rs");
}

TEST(Segment, RefusesAMissingOrRepeatedSection) {
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(two_files(), kFilesTable, 999), error));
  EXPECT_EQ(error, "section 2 is missing");
  EXPECT_FALSE(SegmentReader::parse(with_section(two_files(), 3, ""), error));
  EXPECT_EQ(error, "section 3 appears twice");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(two_files(), 24 + 24 * 4, 999), error));
  EXPECT_EQ(error, "section 5 is missing");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(two_files(), 24 + 24 * 8, 999), error));
  EXPECT_EQ(error, "section 9 is missing");
}

std::uint32_t tri(const char* s) { return text::trigram(s[0], s[1], s[2]); }

core::Symbol symbol(core::SymbolKind kind, std::string name, std::string qualified, core::Span span, std::int32_t parent = -1, core::Span doc = {}) {
  core::Symbol s;
  s.kind = kind;
  s.name = std::move(name);
  s.qualified = std::move(qualified);
  s.signature = std::string(core::symbol_kind_name(kind)) + " " + s.qualified;
  s.span = span;
  s.doc = doc;
  s.parent = parent;
  return s;
}

// A namespace holding a class holding a method, and a free function.
std::vector<core::Symbol> session_symbols() {
  return {symbol(core::SymbolKind::namespace_, "net", "net", {1, 30}), symbol(core::SymbolKind::class_, "Session", "net::Session", {3, 20}, 0, {2, 2}),
          symbol(core::SymbolKind::method, "open", "net::Session::open", {5, 5}, 1),
          symbol(core::SymbolKind::function, "openSession", "net::openSession", {22, 28}, 0)};
}

core::Occurrence occurrence(std::string name, std::uint32_t line, core::OccurrenceRole role = core::OccurrenceRole::reference) {
  return core::Occurrence{std::move(name), line, -1, role};
}

// c.txt's references, out of order and with a definition, which the symbol table holds instead.
std::vector<core::Occurrence> session_references() {
  using core::OccurrenceRole;
  return {occurrence("open", 9, OccurrenceRole::call),
          occurrence("Session", 7),
          occurrence("open", 7, OccurrenceRole::call),
          occurrence("peer", 9),
          occurrence("open", 9),
          occurrence("x", 2, OccurrenceRole::definition),
          occurrence("open", 300)};
}

// Three files whose trigrams overlap; table order is a.txt, b.txt, c.txt.
// Given out of line order; the last three are unsound and dropped: no target, no line, and a
// symbol that is not there.
std::vector<core::Relation> session_relations() {
  return {{core::RelationKind::base, "Stream", 1, 3},
          {core::RelationKind::include, "net/socket.h", -1, 2},
          {core::RelationKind::include, "", -1, 4},
          {core::RelationKind::import, "os", -1, 0},
          {core::RelationKind::base, "Gone", 9, 5}};
}

// c.txt's terms: one given twice for a definition, one with no count, one with no term, and one
// of a symbol that is not there, which counts for the file.
std::vector<core::TermCount> session_terms() {
  return {{"retry", 2, 3}, {"retry", -1, 1}, {"open", 2, 8}, {"session", 1, 8}, {"session", 2, 2}, {"retry", 2, 2}, {"zero", 1, 0}, {"", 1, 4}, {"gone", 9, 2}};
}

std::string indexed() {
  SegmentWriter writer;
  writer.add_file(record("c.txt", 1), text::trigrams("hello world"), session_symbols(), session_references(), session_relations(), session_terms());
  writer.add_file(record("a.txt", 1), text::trigrams("Hello there"), {symbol(core::SymbolKind::heading, "There", "There", {1, 1})}, {occurrence("Open", 1)},
                  {{core::RelationKind::import, "x", -1, 1}}, {{"retry", 0, 1}, {"there", 0, 8}, {"hello", -1, 1}});
  writer.add_file(record("b.txt", 1), text::trigrams("over there"));
  writer.add_file(record("d.png", 1, core::FileKind::binary));
  return writer.finish();
}

TEST(Segment, PostingsListTheFilesHoldingATrigram) {
  const std::string bytes = indexed();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(reader->postings(tri("hel")), (std::vector<std::uint32_t>{0, 2}));
  EXPECT_EQ(reader->postings(tri("HEL")), (std::vector<std::uint32_t>{0, 2}));
  EXPECT_EQ(reader->postings(tri("her")), (std::vector<std::uint32_t>{0, 1}));
  EXPECT_EQ(reader->postings(tri("wor")), (std::vector<std::uint32_t>{2}));
  EXPECT_TRUE(reader->postings(tri("zzz")).empty());
  std::size_t visited = 0;
  std::uint32_t last = 0;
  reader->for_each_posting([&](std::uint32_t t, std::uint32_t file) {
    EXPECT_GE(t, last);
    EXPECT_LT(file, 3u);
    last = t;
    ++visited;
  });
  const std::size_t expected = text::trigrams("hello world").size() + text::trigrams("hello there").size() + text::trigrams("over there").size();
  EXPECT_EQ(visited, expected);
}

TEST(Segment, ReplacingAFileReplacesItsTrigrams) {
  SegmentWriter writer;
  writer.add_file(record("a", 1), text::trigrams("first"));
  writer.add_file(record("a", 2), text::trigrams("second"));
  const std::string bytes = writer.finish();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_TRUE(reader->postings(tri("fir")).empty());
  EXPECT_EQ(reader->postings(tri("sec")), (std::vector<std::uint32_t>{0}));
}

std::size_t section_offset(const std::string& bytes, std::size_t index) {
  std::uint64_t offset;
  std::memcpy(&offset, bytes.data() + 24 + 24 * index + 8, sizeof offset);
  return offset;
}

TEST(Segment, RefusesForgedTrigrams) {
  const std::string good = indexed();
  const std::size_t table = section_offset(good, 2);
  const std::size_t postings = section_offset(good, 3);
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, 24 + 24 * 2 + 16, 13), error));
  EXPECT_EQ(error, "trigram table or postings are not whole entries");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 12, 0), error));
  EXPECT_EQ(error, "trigram table is not ascending");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table, 1u << 24), error));
  EXPECT_EQ(error, "trigram table is not ascending");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 8, 0), error));
  EXPECT_EQ(error, "trigram 0 has its postings out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 4, 0xfffffff0u), error));
  EXPECT_EQ(error, "trigram 0 has its postings out of bounds");
  // A posting that names no file, or breaks the order, ends its list rather than the parse.
  const std::string bad = forge<std::uint32_t>(good, postings, 7);
  const auto reader = SegmentReader::parse(bad, error);
  ASSERT_TRUE(reader) << error;
  std::uint32_t first;
  std::memcpy(&first, good.data() + table, sizeof first);
  EXPECT_TRUE(reader->postings(first).empty());
}

std::string symbols_of(const SegmentReader& reader, std::size_t file) {
  std::string out;
  const auto [first, last] = reader.symbols_of(file);
  for (std::size_t i = first; i < last; ++i) {
    const SymbolRecord s = reader.symbol(i);
    out += std::string(core::symbol_kind_name(s.kind)) + " " + std::string(s.qualified) + " (" + std::string(s.name) + ") " +
           std::to_string(s.span.first_line) + "-" + std::to_string(s.span.last_line) + " doc " + std::to_string(s.doc.first_line) + "-" +
           std::to_string(s.doc.last_line) + " parent " + std::to_string(s.parent) + " file " + std::to_string(s.file) + " | " + std::string(s.signature) +
           "\n";
  }
  return out;
}

TEST(Segment, SymbolsRoundTripFileByFile) {
  const std::string bytes = indexed();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(reader->symbol_count(), 5u);
  EXPECT_EQ(symbols_of(*reader, 0), "heading There (There) 1-1 doc 0-0 parent -1 file 0 | heading There\n");
  EXPECT_EQ(symbols_of(*reader, 1), "");
  EXPECT_EQ(symbols_of(*reader, 2),
            "namespace net (net) 1-30 doc 0-0 parent -1 file 2 | namespace net\n"
            "class net::Session (Session) 3-20 doc 2-2 parent 1 file 2 | class net::Session\n"
            "method net::Session::open (open) 5-5 doc 0-0 parent 2 file 2 | method net::Session::open\n"
            "function net::openSession (openSession) 22-28 doc 0-0 parent 1 file 2 | function net::openSession\n");
  EXPECT_EQ(symbols_of(*reader, 3), "");
}

TEST(Segment, GivesBackAFilesStructure) {
  const std::string bytes = indexed();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  const std::vector<core::Symbol> back = reader->file_symbols(2);
  const std::vector<core::Symbol> given = session_symbols();
  ASSERT_EQ(back.size(), given.size());
  for (std::size_t i = 0; i < given.size(); ++i) {
    EXPECT_EQ(back[i].name, given[i].name);
    EXPECT_EQ(back[i].qualified, given[i].qualified);
    EXPECT_EQ(back[i].signature, given[i].signature);
    EXPECT_EQ(back[i].kind, given[i].kind);
    EXPECT_EQ(back[i].span.first_line, given[i].span.first_line);
    EXPECT_EQ(back[i].span.last_line, given[i].span.last_line);
    EXPECT_EQ(back[i].doc.first_line, given[i].doc.first_line);
    EXPECT_EQ(back[i].parent, given[i].parent);
  }
}

// Lookup by name ignores ASCII case, exact or by prefix, and lists symbols in name order.
TEST(Segment, FindsSymbolsByName) {
  const std::string bytes = indexed();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  const auto names = [&](std::string_view name, bool prefix) {
    std::string out;
    for (const std::uint32_t i : reader->named(name, prefix)) out += std::string(reader->symbol(i).qualified) + ";";
    return out;
  };
  EXPECT_EQ(names("open", false), "net::Session::open;");
  EXPECT_EQ(names("OPEN", false), "net::Session::open;");
  EXPECT_EQ(names("open", true), "net::Session::open;net::openSession;");
  EXPECT_EQ(names("session", false), "net::Session;");
  EXPECT_EQ(names("", true).size(), std::string("There;net;net::Session;net::Session::open;net::openSession;").size());
  EXPECT_EQ(names("zz", true), "");
  EXPECT_EQ(names("Sessio", false), "");
}

TEST(Segment, ReplacingAFileReplacesItsSymbols) {
  SegmentWriter writer;
  writer.add_file(record("a", 1), {}, {symbol(core::SymbolKind::function, "first", "first", {1, 2})});
  writer.add_file(record("a", 2), {}, {symbol(core::SymbolKind::function, "second", "second", {3, 4})});
  const std::string bytes = writer.finish();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_TRUE(reader->named("first", false).empty());
  ASSERT_EQ(reader->named("second", false).size(), 1u);
  EXPECT_EQ(reader->symbol_count(), 1u);
}

// Sections 5 and 6, symbols and names, follow the postings in the table.
TEST(Segment, RefusesForgedSymbols) {
  const std::string good = indexed();
  const std::size_t symbols = section_offset(good, 4);
  const std::size_t names = section_offset(good, 5);
  constexpr std::size_t kRecord = 52;
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, 24 + 24 * 4 + 16, 51), error));
  EXPECT_EQ(error, "symbol table is not whole records");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, symbols, 9), error));
  EXPECT_EQ(error, "symbol 0 names no file, or is out of file order");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, symbols + 4 * kRecord, 1), error));
  EXPECT_EQ(error, "symbol 4 names no file, or is out of file order");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, symbols + 12, 0xffffffffu), error));
  EXPECT_EQ(error, "symbol 0 has a string out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, symbols + 12, 0), error));
  EXPECT_EQ(error, "symbol 0 has a string out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, symbols + 24, 0xfffffff0u), error));
  EXPECT_EQ(error, "symbol 0 has a string out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint8_t>(good, symbols + 48, 99), error));
  EXPECT_EQ(error, "symbol 0 has an unknown kind");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, symbols + 32, 0), error));
  EXPECT_EQ(error, "symbol 0 has a span out of order");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, symbols + 40, 7), error));
  EXPECT_EQ(error, "symbol 0 has a span out of order");
  // The parent must come before the symbol, in the same file.
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, symbols + kRecord + 4, 1), error));
  EXPECT_EQ(error, "symbol 1 has a parent out of order");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, symbols + 2 * kRecord + 4, 0), error));
  EXPECT_EQ(error, "symbol 2 has a parent out of order");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, 24 + 24 * 5 + 16, 3), error));
  EXPECT_EQ(error, "name table does not name every symbol once");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, names, 5), error));
  EXPECT_EQ(error, "name table does not name every symbol once");
}

std::string references_of(const SegmentReader& reader, std::string_view name) {
  std::string out;
  for (const Reference& r : reader.references(name)) {
    out += std::to_string(r.file) + ":" + std::to_string(r.line) + (r.role == core::OccurrenceRole::call ? "c" : "r") + " ";
  }
  return out;
}

// References are kept by exact name, in file and line order, a reference before a call on a line;
// definitions are not kept.
TEST(Segment, ReferencesRoundTripByName) {
  const std::string bytes = indexed();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(references_of(*reader, "open"), "2:7c 2:9r 2:9c 2:300r ");
  EXPECT_EQ(references_of(*reader, "Open"), "0:1r ");
  EXPECT_EQ(references_of(*reader, "OPEN"), "");
  EXPECT_EQ(references_of(*reader, "Session"), "2:7r ");
  EXPECT_EQ(references_of(*reader, "x"), "");
  EXPECT_EQ(references_of(*reader, ""), "");
  EXPECT_EQ(reader->reference_name_count(), 4u);
  std::string all;
  reader->for_each_reference(
      [&](std::string_view name, const Reference& r) { all += std::string(name) + "@" + std::to_string(r.file) + ":" + std::to_string(r.line) + " "; });
  EXPECT_EQ(all, "Open@0:1 open@2:7 open@2:9 open@2:9 open@2:300 peer@2:9 Session@2:7 ");
}

TEST(Segment, ReplacingAFileReplacesItsReferences) {
  SegmentWriter writer;
  writer.add_file(record("a", 1), {}, {}, {occurrence("first", 1)});
  writer.add_file(record("a", 2), {}, {}, {occurrence("second", 3)});
  const std::string bytes = writer.finish();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(references_of(*reader, "first"), "");
  EXPECT_EQ(references_of(*reader, "second"), "0:3r ");
}

core::Occurrence written(std::string name, std::uint32_t line, core::OccurrenceRole role, core::OccurrenceForm form, std::string via = {}) {
  return core::Occurrence{std::move(name), line, -1, role, form, std::move(via)};
}

// Each reference to `name` as "file:line role form[ via]".
std::string written_of(const SegmentReader& reader, std::string_view name) {
  constexpr std::string_view forms[] = {"bare", "local", "qualified", "member", "pointed", "typed", "unknown"};
  std::string out;
  for (const Reference& r : reader.references(name)) {
    out += std::to_string(r.file) + ":" + std::to_string(r.line) + (r.role == core::OccurrenceRole::call ? "c " : "r ") +
           std::string(forms[static_cast<std::size_t>(r.form)]) + (r.via.empty() ? "" : " " + std::string(r.via)) + "\n";
  }
  return out;
}

std::string written_segment() {
  using core::OccurrenceForm;
  using core::OccurrenceRole;
  SegmentWriter writer;
  writer.add_file(
      record("a", 1), {}, {},
      {written("open", 3, OccurrenceRole::call, OccurrenceForm::typed, "net::Session"),
       written("open", 3, OccurrenceRole::call, OccurrenceForm::pointed, "this"),
       written("open", 5, OccurrenceRole::reference, OccurrenceForm::qualified, "net"),
       written("open", 2, OccurrenceRole::call, OccurrenceForm::local, "dropped"), written("open", 9, OccurrenceRole::call, OccurrenceForm::member, ""),
       written("open", 9, OccurrenceRole::reference, OccurrenceForm::unknown), written("open", 4, OccurrenceRole::call, OccurrenceForm::bare)});
  writer.add_file(record("b", 1), {}, {},
                  {written("open", 1, OccurrenceRole::call, OccurrenceForm::member, ".session"),
                   written("close", 1, OccurrenceRole::call, OccurrenceForm::typed, "net::Session")});
  return writer.finish();
}

// A reference keeps how its name was written and what it was reached through. On one line a
// reference still comes before a call, then by form and via. A form that is reached through
// something and does not say what says nothing: it is kept as unknown; a via on any other is dropped.
TEST(Segment, ReferencesKeepHowTheyWereWritten) {
  const std::string bytes = written_segment();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(written_of(*reader, "open"),
            "0:2c local\n"
            "0:3c pointed this\n"
            "0:3c typed net::Session\n"
            "0:4c bare\n"
            "0:5r qualified net\n"
            "0:9r unknown\n"
            "0:9c unknown\n"
            "1:1c member .session\n");
  EXPECT_EQ(written_of(*reader, "close"), "1:1c typed net::Session\n");
}

// Section 10, the vias, is the last in the table: ".session", "net", "net::Session", "this".
TEST(Segment, RefusesForgedVias) {
  const std::string good = written_segment();
  const std::size_t table = section_offset(good, 9);
  const std::size_t runs = section_offset(good, 7);
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, 24 + 24 * 9 + 16, 31), error));
  EXPECT_EQ(error, "via table is not whole entries");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table, 0xfffffff0u), error));
  EXPECT_EQ(error, "via 0 is out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 8 + 4, 0), error));
  EXPECT_EQ(error, "via 1 is out of bounds");
  // "close" has the first run: a file delta, line 1 as a typed call, then via 2. A via that is not
  // in the table, or a form that is none, ends the list rather than the parse.
  // The reader views the bytes it was given, so each forged copy outlives its reader.
  const auto whole = SegmentReader::parse(good, error);
  ASSERT_TRUE(whole) << error;
  EXPECT_EQ(written_of(*whole, "close"), "1:1c typed net::Session\n");
  const std::string no_such_via = forge<std::uint8_t>(good, runs + 2, 4);
  const auto beyond = SegmentReader::parse(no_such_via, error);
  ASSERT_TRUE(beyond) << error;
  EXPECT_EQ(written_of(*beyond, "close"), "");
  EXPECT_EQ(written_of(*beyond, "open"), written_of(*whole, "open"));
  const std::string no_such_form = forge<std::uint8_t>(good, runs + 1, (1u << 4) | (7u << 1) | 1u);
  const auto formless = SegmentReader::parse(no_such_form, error);
  ASSERT_TRUE(formless) << error;
  EXPECT_EQ(written_of(*formless, "close"), "");
  EXPECT_EQ(written_of(*formless, "open"), written_of(*whole, "open"));
}

std::string relations_of(const SegmentReader& reader) {
  std::string out;
  for (std::size_t i = 0; i < reader.relation_count(); ++i) {
    const RelationRecord r = reader.relation(i);
    out += std::to_string(r.file) + ":" + std::to_string(r.line) + " " + std::to_string(static_cast<int>(r.kind)) + " " + std::string(r.target) + " from " +
           std::to_string(r.from) + "\n";
  }
  return out;
}

// Relations are kept file by file in line order, a type's edge naming the segment's symbol; the
// file's own view gives the parser's indices back.
TEST(Segment, RelationsRoundTripFileByFile) {
  const std::string bytes = indexed();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(relations_of(*reader),
            "0:1 1 x from -1\n"
            "2:2 0 net/socket.h from -1\n"
            "2:3 2 Stream from 2\n");
  const auto own = reader->file_relations(2);
  ASSERT_EQ(own.size(), 2u);
  EXPECT_EQ(own[0].kind, core::RelationKind::include);
  EXPECT_EQ(own[0].target, "net/socket.h");
  EXPECT_EQ(own[0].from, -1);
  EXPECT_EQ(own[1].target, "Stream");
  EXPECT_EQ(own[1].from, 1);
  EXPECT_EQ(own[1].line, 3u);
  EXPECT_TRUE(reader->file_relations(1).empty());
  EXPECT_TRUE(reader->file_relations(3).empty());
  EXPECT_TRUE(reader->file_relations(99).empty());
}

// Section 9, the relations, follows the runs in the table. Relation 0 is in file 0, 1 and 2 in
// file 2.
TEST(Segment, RefusesForgedRelations) {
  const std::string good = indexed();
  const std::size_t table = section_offset(good, 8);
  constexpr std::size_t kRecord = 24;
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, 24 + 24 * 8 + 16, 23), error));
  EXPECT_EQ(error, "relation table is not whole records");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table, 9), error));
  EXPECT_EQ(error, "relation 0 names no file, or is out of file order");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table, 3), error));
  EXPECT_EQ(error, "relation 1 names no file, or is out of file order");
  EXPECT_TRUE(SegmentReader::parse(forge<std::uint32_t>(good, table + kRecord, 1), error)) << error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 2 * kRecord, 1), error));
  EXPECT_EQ(error, "relation 2 names no file, or is out of file order");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 8, 0xffffffffu), error));
  EXPECT_EQ(error, "relation 0 has its target out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 12, 0), error));
  EXPECT_EQ(error, "relation 0 has its target out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 16, 0), error));
  EXPECT_EQ(error, "relation 0 has no line");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint8_t>(good, table + 20, 99), error));
  EXPECT_EQ(error, "relation 0 has an unknown kind");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 2 * kRecord + 4, 0), error));
  EXPECT_EQ(error, "relation 2 names a symbol of another file");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 2 * kRecord + 4, 99), error));
  EXPECT_EQ(error, "relation 2 names a symbol of another file");
}

// Sections 7 and 8, reference names and their runs, follow the names in the table. Entry 0 is
// "Open", entry 1 "open".
TEST(Segment, RefusesForgedReferences) {
  const std::string good = indexed();
  const std::size_t table = section_offset(good, 6);
  const std::size_t runs = section_offset(good, 7);
  constexpr std::size_t kEntry = 16;
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, 24 + 24 * 6 + 16, 15), error));
  EXPECT_EQ(error, "reference table is not whole entries");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 4, 0), error));
  EXPECT_EQ(error, "reference name 0 is out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table, 0xfffffff0u), error));
  EXPECT_EQ(error, "reference name 0 is out of bounds");
  std::uint32_t first_name;
  std::memcpy(&first_name, good.data() + table, sizeof first_name);
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + kEntry, first_name), error));
  EXPECT_EQ(error, "reference names are not in order");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 12, 0), error));
  EXPECT_EQ(error, "reference name 0 has its run out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 12, 1000), error));
  EXPECT_EQ(error, "reference name 0 has its run out of bounds");
  // A run ends where the next begins, so a forged offset breaks the run before it.
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 2 * kEntry + 8, 0), error));
  EXPECT_EQ(error, "reference name 1 has its run out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 3 * kEntry + 8, 0xffffu), error));
  EXPECT_EQ(error, "reference name 2 has its run out of bounds");
  // A run that names no file ends its list rather than the parse.
  const std::string no_such_file = forge<std::uint8_t>(good, runs, 0x7f);
  const auto reader = SegmentReader::parse(no_such_file, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(references_of(*reader, "Open"), "");
  EXPECT_EQ(references_of(*reader, "open"), "2:7c 2:9r 2:9c 2:300r ");
}

std::string postings_of(const SegmentReader& reader, std::string_view term) {
  std::string out;
  for (const TermPosting& p : reader.term_postings(term)) out += std::to_string(p.document) + ":" + std::to_string(p.count) + " ";
  return out;
}

std::string lengths_of(const SegmentReader& reader) {
  std::string out;
  for (std::size_t d = 0; d < reader.document_count(); ++d) out += std::to_string(reader.document_length(d)) + " ";
  return out;
}

// The design's store for search by words. The table order is a.txt, b.txt, c.txt, d.png and the
// symbols are a.txt's There, then c.txt's net, Session, open and openSession, so the documents
// are those five and then the four files.
TEST(Segment, TermsRoundTripByTerm) {
  const std::string bytes = indexed();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(segment_version, 1u);
  EXPECT_EQ(reader->document_count(), 9u);
  EXPECT_EQ(reader->term_count(), 6u);
  EXPECT_EQ(postings_of(*reader, "retry"), "0:1 3:5 7:1 ");
  EXPECT_EQ(postings_of(*reader, "session"), "2:8 3:2 ");
  EXPECT_EQ(postings_of(*reader, "open"), "3:8 ");
  EXPECT_EQ(postings_of(*reader, "gone"), "7:2 ");
  EXPECT_EQ(postings_of(*reader, "hello"), "5:1 ");
  EXPECT_EQ(postings_of(*reader, "Retry"), "");
  EXPECT_EQ(postings_of(*reader, "retr"), "");
  EXPECT_EQ(postings_of(*reader, "zero"), "");
  EXPECT_EQ(postings_of(*reader, ""), "");
  // A document's length is the sum of its counts; a namespace and a file with no terms have none.
  EXPECT_EQ(lengths_of(*reader), "9 0 8 15 0 1 0 3 0 ");
  std::string all;
  reader->for_each_term([&](std::string_view term, const TermPosting& p) { all += std::string(term) + "@" + std::to_string(p.document) + " "; });
  EXPECT_EQ(all, "gone@7 hello@5 open@3 retry@0 retry@3 retry@7 session@2 session@3 there@0 ");
}

// What compaction reads back: each file's terms, each symbol an index into the file's own.
TEST(Segment, GivesBackAFilesTerms) {
  const std::string bytes = indexed();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  const auto by_file = reader->terms_by_file();
  ASSERT_EQ(by_file.size(), 4u);
  const auto shown = [](const std::vector<core::TermCount>& terms) {
    std::string out;
    for (const core::TermCount& t : terms) out += t.term + "/" + std::to_string(t.symbol) + "=" + std::to_string(t.count) + " ";
    return out;
  };
  EXPECT_EQ(shown(by_file[0]), "hello/-1=1 retry/0=1 there/0=8 ");
  EXPECT_EQ(shown(by_file[1]), "");
  EXPECT_EQ(shown(by_file[2]), "gone/-1=2 open/2=8 retry/2=5 retry/-1=1 session/1=8 session/2=2 ");
  EXPECT_EQ(shown(by_file[3]), "");
}

TEST(Segment, ReplacingAFileReplacesItsTerms) {
  SegmentWriter writer;
  writer.add_file(record("a", 1), {}, {}, {}, {}, {{"first", -1, 2}});
  writer.add_file(record("a", 2), {}, {}, {}, {}, {{"second", -1, 3}});
  const std::string bytes = writer.finish();
  std::string error;
  const auto reader = SegmentReader::parse(bytes, error);
  ASSERT_TRUE(reader) << error;
  EXPECT_EQ(postings_of(*reader, "first"), "");
  EXPECT_EQ(postings_of(*reader, "second"), "0:3 ");
  EXPECT_EQ(lengths_of(*reader), "3 ");
}

TEST(Segment, RefusesASegmentWithoutItsTerms) {
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(indexed(), 24 + 24 * 10, 999), error));
  EXPECT_EQ(error, "section 11 is missing");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(indexed(), 24 + 24 * 11, 999), error));
  EXPECT_EQ(error, "section 12 is missing");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(indexed(), 24 + 24 * 12, 999), error));
  EXPECT_EQ(error, "section 13 is missing");
}

TEST(Segment, RefusesForgedTerms) {
  const std::string good = indexed();
  const std::size_t table = section_offset(good, 10);
  const std::size_t runs = section_offset(good, 11);
  constexpr std::size_t kEntry = 16;
  std::string error;
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, 24 + 24 * 10 + 16, 15), error));
  EXPECT_EQ(error, "term table is not whole entries");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 4, 0), error));
  EXPECT_EQ(error, "term 0 is out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table, 0xfffffff0u), error));
  EXPECT_EQ(error, "term 0 is out of bounds");
  // The second term given the first's bytes: each term is there once.
  std::uint32_t first[2];
  std::memcpy(first, good.data() + table, sizeof first);
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(forge<std::uint32_t>(good, table + kEntry, first[0]), table + kEntry + 4, first[1]), error));
  EXPECT_EQ(error, "terms are not in order");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 12, 0), error));
  EXPECT_EQ(error, "term 0 has its run out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 12, 1000), error));
  EXPECT_EQ(error, "term 0 has its run out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 2 * kEntry + 8, 0), error));
  EXPECT_EQ(error, "term 1 has its run out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint32_t>(good, table + 3 * kEntry + 8, 0xffffu), error));
  EXPECT_EQ(error, "term 2 has its run out of bounds");
  EXPECT_FALSE(SegmentReader::parse(forge<std::uint64_t>(good, 24 + 24 * 12 + 16, 32), error));
  EXPECT_EQ(error, "document lengths are not one for each document");
  // A run is checked as it is read: a document that is not there, one out of order, or a count of
  // nothing ends the list rather than the parse. The runs lie in term order, two bytes a posting.
  const auto read = [&](const std::string& bytes, std::string_view term) {
    const auto reader = SegmentReader::parse(bytes, error);
    return reader ? postings_of(*reader, term) : "refused: " + error;
  };
  EXPECT_EQ(read(forge<std::uint8_t>(good, runs, 0x7f), "gone"), "");
  EXPECT_EQ(read(forge<std::uint8_t>(good, runs, 0x7f), "retry"), "0:1 3:5 7:1 ");
  EXPECT_EQ(read(forge<std::uint8_t>(good, runs + 8, 0), "retry"), "0:1 ");
  EXPECT_EQ(read(forge<std::uint8_t>(good, runs + 11, 0), "retry"), "0:1 3:5 ");
}

// The fuzz target's body over deterministic mutations of a valid segment, resealed so that they
// reach the structure; the sanitizer runs make this the Mac's stand-in for libFuzzer.
TEST(Segment, SurvivesResealedMutations) {
  const std::string good = indexed();
  std::uint64_t state = 0x9e3779b97f4a7c15ULL;
  const auto next = [&] {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
  };
  for (int round = 0; round < 5000; ++round) {
    std::string bytes = good;
    const int edits = 1 + static_cast<int>(next() % 4);
    for (int e = 0; e < edits; ++e) {
      const std::size_t at = 24 + next() % (bytes.size() - 24);
      bytes[at] = static_cast<char>(next());
    }
    if (next() % 8 == 0) bytes.resize(24 + next() % (bytes.size() - 24));
    probe(bytes, true);
  }
  SUCCEED();
}

}  // namespace
}  // namespace argus::store

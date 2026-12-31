//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/store/store.h"

#include <gtest/gtest.h>

#include "argus/core/model.h"
#include "argus/store/segment.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/version.h"

namespace argus::store {
namespace {

using namespace std::chrono_literals;

const std::string kDir = "/cache/argus/0123456789abcdef";

FileRecord record(std::string_view path, std::uint64_t size, core::FileKind kind = core::FileKind::text) {
  FileRecord r;
  r.path = path;
  r.size = size;
  r.kind = kind;
  return r;
}

Store::Build files_of(std::vector<FileRecord> records) {
  return [records](const Snapshot&) -> std::optional<std::string> {
    SegmentWriter writer;
    for (const auto& r : records) writer.add_file(r);
    return writer.finish();
  };
}

std::vector<std::string> paths_of(const Snapshot& snapshot) {
  std::vector<std::string> out;
  for (const auto* f : snapshot.files()) out.emplace_back(f->record.path);
  return out;
}

std::vector<std::string> segment_files(test::FakeFiles& files) {
  std::vector<std::string> out;
  for (const auto& e : files.list(kDir)) {
    if (e.name.size() > 4 && e.name.substr(e.name.size() - 4) == ".seg") out.push_back(e.name);
  }
  return out;
}

TEST(Manifest, RoundTrips) {
  const Manifest m{7, {"0000000000000001.seg", "0000000000000007.seg"}};
  std::string error;
  const auto back = parse_manifest(format_manifest(m), error);
  ASSERT_TRUE(back) << error;
  EXPECT_EQ(back->generation, 7u);
  EXPECT_EQ(back->segments, m.segments);
  EXPECT_NE(format_manifest(m).find("\nstructure " + std::to_string(core::structure_version) + "\n"), std::string::npos);
}

TEST(Manifest, RefusesWhatItDoesNotUnderstand) {
  std::string error;
  EXPECT_FALSE(parse_manifest("", error));
  const std::string structure = "structure " + std::to_string(core::structure_version) + "\n";
  EXPECT_FALSE(parse_manifest("", error));
  EXPECT_FALSE(parse_manifest("argus-manifest 1\ngeneration 1\n", error));  // no structure version
  EXPECT_FALSE(parse_manifest("argus-manifest 2\n" + structure + "generation 1\n", error));
  EXPECT_FALSE(parse_manifest("argus-manifest 0\ngeneration 1\n", error));
  EXPECT_FALSE(parse_manifest("argus-manifest 1\nstructure " + std::to_string(core::structure_version + 1) + "\ngeneration 1\n", error));
  EXPECT_NE(error.find("structure"), std::string::npos) << error;
  EXPECT_FALSE(parse_manifest("argus-manifest 1\nstructure x\ngeneration 1\n", error));
  EXPECT_FALSE(parse_manifest("argus-manifest 1\n" + structure + "generation x\n", error));
  EXPECT_FALSE(parse_manifest("argus-manifest 1\n" + structure + "generation 99999999999999999999999\n", error));
  EXPECT_FALSE(parse_manifest("argus-manifest 1\n" + structure + "generation 1\nsegment ../../etc/passwd\n", error));
  EXPECT_FALSE(parse_manifest("argus-manifest 1\n" + structure + "generation 1\nsegment 000000000000000G.seg\n", error));
  EXPECT_FALSE(parse_manifest("argus-manifest 1\n" + structure + "generation 1\nsurprise\n", error));
  EXPECT_TRUE(parse_manifest("argus-manifest 1\n" + structure + "generation 1\nsegment 0000000000000001.seg\n", error)) << error;
}

TEST(StoreDirectory, OnePerRootUnderItsFormat) {
  const std::string a = store_directory("/c", "/w/a");
  EXPECT_EQ(a, store_directory("/c", "/w/a"));
  EXPECT_NE(a, store_directory("/c", "/w/b"));
  EXPECT_EQ(a, "/c/" + format_name() + "/" + store_name("/w/a"));
  EXPECT_EQ(store_name("/w/a").size(), 16u);
}

// Servers of two versions on one tree keep two stores, not one each rebuilds in turn. The release
// is part of the name, so no change to what a parse holds can leave a release reading another's
// parses (Tom: "Key by release"); the names of the releases before are still format names, for gc.
TEST(StoreDirectory, TheFormatNamesEveryVersionTheReaderChecksAndTheRelease) {
  EXPECT_EQ(format_name(), "f" + std::to_string(manifest_version) + "." + std::to_string(segment_version) + "." + std::to_string(core::structure_version) +
                               "-" + std::string(argus::version));
  EXPECT_TRUE(is_format_name(format_name()));
  EXPECT_TRUE(is_format_name("f12.3.40"));
  EXPECT_TRUE(is_format_name("f1.1.5-0.1.9"));
  EXPECT_FALSE(is_format_name("f1.1.5-"));
  EXPECT_FALSE(is_format_name("f1.1.5-0.1"));
  EXPECT_FALSE(is_format_name("f1.1.5-0.1.9x"));
  EXPECT_FALSE(is_format_name("f1.1-0.1.9"));
  EXPECT_FALSE(is_format_name("f1.1"));
  EXPECT_FALSE(is_format_name("f1..1"));
  EXPECT_FALSE(is_format_name("f1.1.1x"));
  EXPECT_FALSE(is_format_name("g1.1.1"));
  EXPECT_FALSE(is_format_name("0123456789abcdef"));
}

TEST(Store, AnAbsentStoreIsEmpty) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  const auto snapshot = store.snapshot();
  EXPECT_EQ(snapshot->generation(), 0u);
  EXPECT_EQ(snapshot->file_count(), 0u);
  EXPECT_TRUE(snapshot->discarded().empty());
  EXPECT_EQ(files.writes(), 0u);
}

TEST(Store, PublishesASegmentAndAManifest) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  ASSERT_EQ(store.publish(files_of({record("b", 2), record("a", 1)}), 1s), Outcome::published);
  const auto snapshot = store.snapshot();
  EXPECT_EQ(snapshot->generation(), 1u);
  EXPECT_EQ(paths_of(*snapshot), (std::vector<std::string>{"a", "b"}));
  ASSERT_NE(snapshot->find("b"), nullptr);
  EXPECT_EQ(snapshot->find("b")->record.size, 2u);
  EXPECT_EQ(snapshot->find("c"), nullptr);
  EXPECT_EQ(files.bytes_of(kDir + "/root"), "/w/r\n");
}

// Opening a segment reads and checks every byte of it, so a store opens each once while the
// manifest names it, and sees at once what another writer publishes.
TEST(Store, OpensTheSameStateOnce) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  Store other(files, kDir, "/w/r");
  ASSERT_EQ(store.publish(files_of({record("a", 1)}), 1s), Outcome::published);
  const auto first = store.snapshot();
  EXPECT_EQ(store.snapshot(), first);
  EXPECT_EQ(store.publish([](const Snapshot&) { return std::optional<std::string>(); }, 1s), Outcome::nothing_to_do);
  EXPECT_EQ(store.snapshot(), first);

  ASSERT_EQ(other.publish(files_of({record("b", 2)}), 1s), Outcome::published);
  const auto second = store.snapshot();
  EXPECT_NE(second, first);
  EXPECT_EQ(paths_of(*second), (std::vector<std::string>{"a", "b"}));
  EXPECT_EQ(paths_of(*first), (std::vector<std::string>{"a"}));  // what was handed out stays as it was
}

TEST(Store, ANewerSegmentReplacesAndDeletes) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  store.publish(files_of({record("a", 1), record("b", 1), record("c", 1)}), 1s);
  store.publish(files_of({record("b", 2), record("c", 0, core::FileKind::deleted), record("d", 1)}), 1s);
  const auto snapshot = store.snapshot();
  EXPECT_EQ(snapshot->generation(), 2u);
  EXPECT_EQ(snapshot->segments().size(), 2u);
  EXPECT_EQ(paths_of(*snapshot), (std::vector<std::string>{"a", "b", "d"}));
  EXPECT_EQ(snapshot->find("b")->record.size, 2u);
  EXPECT_EQ(snapshot->find("b")->segment, 1u);
  EXPECT_EQ(snapshot->find("a")->segment, 0u);
}

TEST(Store, TheLoserOfARaceFindsTheWorkDone) {
  test::FakeFiles files;
  Store first(files, kDir, "/w/r");
  Store second(files, kDir, "/w/r");
  first.publish(files_of({record("a", 5)}), 1s);
  const std::size_t writes = files.writes();
  // The second process saw the same edit; under the lock it sees that the first indexed it.
  const auto outcome = second.publish(
      [](const Snapshot& current) -> std::optional<std::string> {
        const auto* a = current.find("a");
        if (a != nullptr && a->record.size == 5) return std::nullopt;
        return SegmentWriter{}.finish();
      },
      1s);
  EXPECT_EQ(outcome, Outcome::nothing_to_do);
  EXPECT_EQ(files.writes(), writes);
}

TEST(Store, BusyWhenAnotherWriterHoldsTheLock) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  files.hold_lock(kDir + "/lock", true);
  EXPECT_EQ(store.publish(files_of({record("a", 1)}), 10ms), Outcome::busy);
  files.hold_lock(kDir + "/lock", false);
  EXPECT_EQ(store.publish(files_of({record("a", 1)}), 10ms), Outcome::published);
}

TEST(Store, AnotherFormatReadsEmptyAndIsReplacedWhole) {
  test::FakeFiles files;
  files.put(kDir + "/manifest", "argus-manifest 9\ngeneration 4\n");
  files.put(kDir + "/0000000000000004.seg", "old");
  Store store(files, kDir, "/w/r");
  const auto before = store.snapshot();
  EXPECT_EQ(before->file_count(), 0u);
  EXPECT_FALSE(before->discarded().empty());
  ASSERT_EQ(store.publish(files_of({record("a", 1)}), 1s), Outcome::published);
  const auto after = store.snapshot();
  EXPECT_TRUE(after->discarded().empty());
  EXPECT_EQ(after->segments().size(), 1u);
  EXPECT_EQ(segment_files(files), (std::vector<std::string>{"0000000000000001.seg"}));
}

// A store whose structure another walk gave is not read; the next publish builds it again whole.
TEST(Store, AnotherStructureVersionIsBuiltAgain) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  ASSERT_EQ(store.publish(files_of({record("a", 1)}), 1s), Outcome::published);
  std::string manifest = files.read(kDir + "/manifest", 4096).value_or("");
  const std::string line = "\nstructure " + std::to_string(core::structure_version) + "\n";
  ASSERT_NE(manifest.find(line), std::string::npos) << manifest;
  manifest.replace(manifest.find(line), line.size(), "\nstructure " + std::to_string(core::structure_version + 1) + "\n");
  files.put(kDir + "/manifest", manifest);
  const auto before = store.snapshot();
  EXPECT_EQ(before->file_count(), 0u);
  EXPECT_NE(before->discarded().find("structure"), std::string::npos) << before->discarded();
  ASSERT_EQ(store.publish(files_of({record("b", 1)}), 1s), Outcome::published);
  const auto after = store.snapshot();
  EXPECT_TRUE(after->discarded().empty());
  EXPECT_EQ(paths_of(*after), (std::vector<std::string>{"b"}));
  EXPECT_EQ(segment_files(files), (std::vector<std::string>{"0000000000000001.seg"}));
}

TEST(Store, AMissingOrCorruptSegmentDiscardsTheStore) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  store.publish(files_of({record("a", 1)}), 1s);
  files.put(kDir + "/0000000000000001.seg", "ARGUS garbage");
  EXPECT_NE(store.snapshot()->discarded().find("0000000000000001.seg"), std::string::npos);
  files.erase(kDir + "/0000000000000001.seg");
  EXPECT_NE(store.snapshot()->discarded().find("0000000000000001.seg"), std::string::npos);
}

TEST(Store, CompactionFoldsSegmentsAndRemovesOrphans) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  store.publish(files_of({record("a", 1), record("b", 1)}), 1s);
  store.publish(files_of({record("b", 2)}), 1s);  // replaced, not removed: a removal folds at once
  store.publish(files_of({record("c", 3)}), 1s);
  files.put(kDir + "/00000000000000ff.seg", "an orphan a crashed writer left");
  const auto before = store.snapshot();
  EXPECT_EQ(store.compact(3, 1s), Outcome::nothing_to_do);
  ASSERT_EQ(store.compact(2, 1s), Outcome::published);
  const auto after = store.snapshot();
  EXPECT_EQ(after->segments().size(), 1u);
  EXPECT_EQ(paths_of(*after), (std::vector<std::string>{"a", "b", "c"}));
  EXPECT_EQ(after->find("b")->record.size, 2u);
  EXPECT_EQ(segment_files(files), (std::vector<std::string>{"0000000000000004.seg"}));
  // A snapshot opened before keeps its view.
  EXPECT_EQ(paths_of(*before), (std::vector<std::string>{"a", "b", "c"}));
  EXPECT_EQ(before->find("c")->record.size, 3u);
  EXPECT_EQ(store.compact(1, 1s), Outcome::nothing_to_do);
}

// Compaction carries each live file's symbols into the merged segment, and only the live copy's.
TEST(Store, CompactionKeepsTheSymbols) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  const auto with_symbols = [](std::string_view path, std::vector<std::string> names) {
    return [path, names](const Snapshot&) -> std::optional<std::string> {
      std::vector<core::Symbol> symbols;
      for (const auto& n : names) {
        core::Symbol s;
        s.name = n;
        s.qualified = "ns::" + n;
        s.span = {1, 2};
        s.parent = symbols.empty() ? -1 : 0;
        symbols.push_back(s);
      }
      SegmentWriter writer;
      writer.add_file(record(path, 1), {}, std::move(symbols));
      return writer.finish();
    };
  };
  store.publish(with_symbols("a.cpp", {"old"}), 1s);
  store.publish(with_symbols("b.cpp", {"Outer", "inner"}), 1s);
  store.publish(with_symbols("a.cpp", {"current"}), 1s);
  ASSERT_EQ(store.compact(1, 1s), Outcome::published);
  const auto after = store.snapshot();
  ASSERT_EQ(after->segments().size(), 1u);
  const SegmentReader& merged = after->segments()[0];
  EXPECT_EQ(merged.symbol_count(), 3u);
  EXPECT_TRUE(merged.named("old", false).empty());
  ASSERT_EQ(merged.named("current", false).size(), 1u);
  const std::vector<core::Symbol> b = merged.file_symbols(after->find("b.cpp")->index);
  ASSERT_EQ(b.size(), 2u);
  EXPECT_EQ(b[0].qualified, "ns::Outer");
  EXPECT_EQ(b[1].qualified, "ns::inner");
  EXPECT_EQ(b[1].parent, 0);
}

// Compaction carries each live file's references, as it does its symbols.
TEST(Store, CompactionKeepsTheReferences) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  const auto with_references = [](std::string path, std::vector<std::string> names) {
    return [path, names](const Snapshot&) -> std::optional<std::string> {
      std::vector<core::Occurrence> occurrences;
      std::uint32_t line = 0;
      for (const auto& n : names) occurrences.push_back(core::Occurrence{n, ++line, -1, core::OccurrenceRole::call});
      SegmentWriter writer;
      writer.add_file(record(path, 1), {}, {}, std::move(occurrences));
      return writer.finish();
    };
  };
  store.publish(with_references("a.cpp", {"old"}), 1s);
  store.publish(with_references("b.cpp", {"open", "close", "open"}), 1s);
  store.publish(with_references("a.cpp", {"open"}), 1s);
  ASSERT_EQ(store.compact(1, 1s), Outcome::published);
  const auto after = store.snapshot();
  ASSERT_EQ(after->segments().size(), 1u);
  const SegmentReader& merged = after->segments()[0];
  EXPECT_TRUE(merged.references("old").empty());
  const std::uint32_t a = after->find("a.cpp")->index;
  const std::uint32_t b = after->find("b.cpp")->index;
  std::string open;
  for (const Reference& r : merged.references("open")) {
    open += (r.file == a ? "a:" : r.file == b ? "b:" : "?:") + std::to_string(r.line) + (r.role == core::OccurrenceRole::call ? "c " : "r ");
  }
  EXPECT_EQ(open, "a:1c b:1c b:3c ");
  EXPECT_EQ(merged.references("close").size(), 1u);
}

// Compaction carries the terms: a document's number changes with its file's place, its counts
// and its length do not, and a replaced file's terms are gone.
TEST(Store, CompactionKeepsTheTerms) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  const auto with_terms = [](std::string path, std::vector<std::string> names, std::vector<core::TermCount> terms) {
    return [path, names, terms](const Snapshot&) -> std::optional<std::string> {
      std::vector<core::Symbol> symbols;
      for (const auto& n : names) {
        core::Symbol s;
        s.name = n;
        s.qualified = n;
        s.span = {1, 2};
        symbols.push_back(s);
      }
      SegmentWriter writer;
      writer.add_file(record(path, 1), {}, std::move(symbols), {}, {}, terms);
      return writer.finish();
    };
  };
  store.publish(with_terms("a.cpp", {}, {{"old", -1, 4}}), 1s);
  store.publish(with_terms("b.cpp", {"open", "close"}, {{"open", 0, 8}, {"retry", 0, 2}, {"retry", 1, 1}, {"close", 1, 8}, {"licence", -1, 3}}), 1s);
  store.publish(with_terms("a.cpp", {"main"}, {{"retry", 0, 5}, {"main", 0, 8}}), 1s);
  ASSERT_EQ(store.compact(1, 1s), Outcome::published);
  const auto after = store.snapshot();
  ASSERT_EQ(after->segments().size(), 1u);
  const SegmentReader& merged = after->segments()[0];
  // The symbols are a.cpp's main, then b.cpp's open and close; the files follow them.
  ASSERT_EQ(merged.document_count(), 5u);
  const auto postings = [&](std::string_view term) {
    std::string out;
    for (const TermPosting& p : merged.term_postings(term)) out += std::to_string(p.document) + ":" + std::to_string(p.count) + " ";
    return out;
  };
  EXPECT_EQ(postings("old"), "");
  EXPECT_EQ(postings("retry"), "0:5 1:2 2:1 ");
  EXPECT_EQ(postings("licence"), "4:3 ");
  EXPECT_EQ(postings("main"), "0:8 ");
  std::string lengths;
  for (std::size_t d = 0; d < merged.document_count(); ++d) lengths += std::to_string(merged.document_length(d)) + " ";
  EXPECT_EQ(lengths, "13 10 9 0 3 ");
}

// A reference carried by compaction still says how it was written.
TEST(Store, CompactionKeepsHowAReferenceWasWritten) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  const auto with = [](std::string path, core::OccurrenceForm form, std::string via) {
    return [=](const Snapshot&) -> std::optional<std::string> {
      SegmentWriter writer;
      writer.add_file(record(path, 1), {}, {}, {core::Occurrence{"open", 4, -1, core::OccurrenceRole::call, form, via}});
      return writer.finish();
    };
  };
  store.publish(with("a.cpp", core::OccurrenceForm::typed, "net::Session"), 1s);
  store.publish(with("b.cpp", core::OccurrenceForm::pointed, "this"), 1s);
  store.publish(with("c.cpp", core::OccurrenceForm::local, ""), 1s);
  ASSERT_EQ(store.compact(1, 1s), Outcome::published);
  const auto after = store.snapshot();
  ASSERT_EQ(after->segments().size(), 1u);
  std::string open;
  for (const Reference& r : after->segments()[0].references("open")) {
    open += std::to_string(r.file) + ":" + std::to_string(r.line) + " " + std::to_string(static_cast<int>(r.form)) + " " + std::string(r.via) + "\n";
  }
  EXPECT_EQ(open, "0:4 5 net::Session\n1:4 4 this\n2:4 1 \n");
}

// A type's edge still names its own type once the files' symbols are renumbered by the merge.
TEST(Store, CompactionKeepsTheRelations) {
  test::FakeFiles files;
  Store store(files, kDir, "/w/r");
  const auto type = [](std::string name, std::uint32_t line) {
    core::Symbol s;
    s.name = name;
    s.qualified = name;
    s.kind = core::SymbolKind::class_;
    s.span = {line, line};
    return s;
  };
  const auto with = [](std::string path, std::vector<core::Symbol> symbols, std::vector<core::Relation> relations) {
    return [=](const Snapshot&) -> std::optional<std::string> {
      SegmentWriter writer;
      writer.add_file(record(path, 1), {}, symbols, {}, relations);
      return writer.finish();
    };
  };
  store.publish(with("b.cpp", {type("Old", 1)}, {{core::RelationKind::base, "Gone", 0, 1}}), 1s);
  store.publish(with("a.cpp", {type("A1", 1), type("A2", 2)}, {{core::RelationKind::include, "a.h", -1, 1}}), 1s);
  store.publish(with("b.cpp", {type("B", 3)}, {{core::RelationKind::include, "b.h", -1, 1}, {core::RelationKind::base, "A2", 0, 3}}), 1s);
  ASSERT_EQ(store.compact(1, 1s), Outcome::published);
  const auto after = store.snapshot();
  ASSERT_EQ(after->segments().size(), 1u);
  const SegmentReader& merged = after->segments()[0];
  ASSERT_EQ(merged.relation_count(), 3u);
  const auto b = merged.file_relations(after->find("b.cpp")->index);
  ASSERT_EQ(b.size(), 2u);
  EXPECT_EQ(b[0].target, "b.h");
  EXPECT_EQ(b[1].target, "A2");
  EXPECT_EQ(b[1].kind, core::RelationKind::base);
  EXPECT_EQ(b[1].from, 0);
  const RelationRecord base = merged.relation(2);
  ASSERT_GE(base.from, 0);
  EXPECT_EQ(merged.symbol(static_cast<std::size_t>(base.from)).name, "B");
}

}  // namespace
}  // namespace argus::store

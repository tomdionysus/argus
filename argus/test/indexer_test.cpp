//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/indexer.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>

#include "argus/core/text.h"
#include "argus/index/config.h"
#include "argus/lang/parser.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"
#include "argus/text/trigram.h"

namespace argus::index {
namespace {

using core::FileKind;
using core::Language;

const std::string kRoot = "/w/r";
const std::string kStore = "/cache/argus/r";

struct World {
  test::FakeFiles files;
  test::FakeProcess process;
  test::CaptureLog log;
  FileSet file_set{files, process};
  store::Store store{files, kStore, kRoot};
  test::InlineExecutor executor{3};
  lang::Parser parser;
  std::vector<std::string> parsed;   // the languages and sources the indexer asked to parse
  std::vector<std::size_t> workers;  // and the workers that asked
  Indexer indexer{files,
                  file_set,
                  store,
                  executor,
                  [this](std::size_t worker, Language language, std::string_view source) {
                    parsed.push_back(std::string(core::language_name(language)) + ":" + std::string(source));
                    workers.push_back(worker);
                    return parser.parse(language, source);
                  },
                  port::Logger(log, "index")};
  IndexOptions options;

  World() {
    options.max_parse_bytes = 64;
    files.put(kRoot + "/main.cpp", "int main() {}\n");
    files.put(kRoot + "/util.h", "#pragma once\n");
    files.put(kRoot + "/notes.txt", "plain words\n");
    files.put(kRoot + "/logo.png", std::string("\x89PNG\r\n\x1a\n\0\0", 10));
    files.put(kRoot + "/big.c", std::string(100, 'x'));
    files.put(kRoot + "/bin/run", "#!/bin/sh\necho hi\n");
  }
  const store::FileRecord* record(const std::string& path) {
    _last = store.snapshot();
    const auto* found = _last->find(path);
    return found == nullptr ? nullptr : &found->record;
  }

 private:
  std::shared_ptr<const store::Snapshot> _last;
};

TEST(Indexer, IndexesEveryFileOfTheSetByKindAndLanguage) {
  World w;
  const IndexReport report = w.indexer.refresh(kRoot, w.options);
  ASSERT_TRUE(report.ok) << report.error;
  EXPECT_EQ(report.outcome, store::Outcome::published);
  EXPECT_EQ(report.files, 6u);
  EXPECT_EQ(report.changed, 6u);
  EXPECT_EQ(w.record("main.cpp")->kind, FileKind::structured);
  EXPECT_EQ(w.record("main.cpp")->language, Language::cpp);
  EXPECT_EQ(w.record("util.h")->language, Language::cpp);  // the repository holds C++
  EXPECT_EQ(w.record("notes.txt")->kind, FileKind::text);
  EXPECT_EQ(w.record("logo.png")->kind, FileKind::binary);
  EXPECT_EQ(w.record("big.c")->kind, FileKind::too_large);
  EXPECT_EQ(w.record("big.c")->language, Language::c);
  EXPECT_EQ(w.record("bin/run")->language, Language::shell);
  EXPECT_EQ(w.record("notes.txt")->hash, core::content_hash("plain words\n"));
}

// Structured files under the parse bound are parsed, and their symbols published with them;
// nothing else is parsed.
TEST(Indexer, ParsesStructuredFiles) {
  World w;
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  std::sort(w.parsed.begin(), w.parsed.end());
  EXPECT_EQ(w.parsed, (std::vector<std::string>{"cpp:#pragma once\n", "cpp:int main() {}\n", "shell:#!/bin/sh\necho hi\n"}));
  const auto snapshot = w.store.snapshot();
  const auto* main = snapshot->find("main.cpp");
  ASSERT_NE(main, nullptr);
  const std::vector<core::Symbol> symbols = snapshot->segments()[main->segment].file_symbols(main->index);
  ASSERT_EQ(symbols.size(), 1u);
  EXPECT_EQ(symbols[0].qualified, "main");
  EXPECT_EQ(symbols[0].kind, core::SymbolKind::function);
  for (const std::size_t worker : w.workers) EXPECT_LT(worker, 3u);
  // Unchanged, nothing is parsed again.
  w.parsed.clear();
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  EXPECT_TRUE(w.parsed.empty());
}

// The design: a cold or large build takes the root's build lock for its parse, so ten servers
// starting on one root parse it once. One that waited for the lock stats again under it and
// finds the work done (the LDC, 0.1.6: ten cold builds on one root took 24 s against 4.5 s).
TEST(Indexer, ABuildThatWaitedForAnotherParsesNothingAgain) {
  World w;
  store::Store other_store{w.files, kStore, kRoot};
  Indexer other{w.files,
                w.file_set,
                other_store,
                w.executor,
                [&w](std::size_t, Language language, std::string_view source) {
                  w.parsed.push_back(std::string(core::language_name(language)) + ":" + std::string(source));
                  return w.parser.parse(language, source);
                },
                port::Logger(w.log, "index")};
  w.options.shared_build_above = 0;
  bool first = true;
  w.files.before_lock = [&](const std::string& path) {
    if (path != kStore + "/build" || !first) return;
    first = false;  // the other builder holds the lock, and finishes, before this one has it
    ASSERT_TRUE(other.refresh(kRoot, w.options).ok);
  };
  const IndexReport report = w.indexer.refresh(kRoot, w.options);
  ASSERT_TRUE(report.ok) << report.error;
  EXPECT_FALSE(first) << "no build lock was taken";
  std::sort(w.parsed.begin(), w.parsed.end());
  EXPECT_EQ(w.parsed, (std::vector<std::string>{"cpp:#pragma once\n", "cpp:int main() {}\n", "shell:#!/bin/sh\necho hi\n"}));
  EXPECT_EQ(report.changed, 0u);
  EXPECT_EQ(report.built_elsewhere, 6u) << "said, so that 0 indexed does not read as nothing to do";
  EXPECT_EQ(w.record("main.cpp")->kind, FileKind::structured);
}

// A small change takes no build lock: a lone edit never waits behind another's large build.
TEST(Indexer, ASmallChangeTakesNoBuildLock) {
  World w;
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  w.files.put(kRoot + "/main.cpp", "int main() { return 0; }\n");
  std::vector<std::string> locked;
  w.files.before_lock = [&](const std::string& path) { locked.push_back(path); };
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  EXPECT_EQ(std::count(locked.begin(), locked.end(), kStore + "/build"), 0);
}

// The binary test reads the first block of the file; a character that the block's end
// cuts in two is still text, as it was in an HTML page of Boost's.
TEST(Indexer, ACharacterCutByTheFirstBlockIsStillText) {
  World w;
  w.options.max_parse_bytes = 1 << 20;
  const std::string page = std::string(8191, 'a') + "\xe2\x80\x94 deprecated\n";
  w.files.put(kRoot + "/page.html", page);
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  EXPECT_EQ(w.record("page.html")->kind, FileKind::text);
}

// Text that is not UTF-8 is text: Boost's Latin-1 documentation is searched.
TEST(Indexer, Latin1IsText) {
  World w;
  w.files.put(kRoot + "/ratio.qbk", "Copyright \xa9 2008 Vicente J. Botet Escrib\xe1\n");
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  EXPECT_EQ(w.record("ratio.qbk")->kind, FileKind::text);
}

TEST(Indexer, NothingChangedWritesNothing) {
  World w;
  w.indexer.refresh(kRoot, w.options);
  const std::size_t writes = w.files.writes();
  const IndexReport report = w.indexer.refresh(kRoot, w.options);
  ASSERT_TRUE(report.ok) << report.error;
  EXPECT_EQ(report.outcome, store::Outcome::nothing_to_do);
  EXPECT_EQ(report.changed, 0u);
  EXPECT_EQ(w.files.writes(), writes);
}

std::vector<std::string> holding(store::Store& store, const char* t) {
  const auto snap = store.snapshot();
  std::vector<std::string> out;
  for (const auto* f : snap->holding(text::trigram(t[0], t[1], t[2]))) out.emplace_back(f->record.path);
  std::sort(out.begin(), out.end());
  return out;
}

TEST(Indexer, IndexesTheTextOfEveryFileButBinaries) {
  World w;
  w.files.put(kRoot + "/logo.png", std::string("\x89PNG\0main", 9));
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  EXPECT_EQ(holding(w.store, "mai"), (std::vector<std::string>{"main.cpp"}));
  EXPECT_EQ(holding(w.store, "WOR"), (std::vector<std::string>{"notes.txt"}));
  EXPECT_EQ(holding(w.store, "xxx"), (std::vector<std::string>{"big.c"}));  // too large to parse, not to search
  EXPECT_EQ(holding(w.store, "ech"), (std::vector<std::string>{"bin/run"}));
  EXPECT_TRUE(holding(w.store, "PNG").empty());
}

// The documents of a file, by name: its definitions' then its own text, each with its terms.
std::string words_of(store::Store& store, const std::string& path) {
  const auto snap = store.snapshot();
  const auto* f = snap->find(path);
  if (f == nullptr) return "absent";
  const store::SegmentReader& segment = snap->segments()[f->segment];
  const auto [first, last] = segment.symbols_of(f->index);
  std::string out;
  const auto document = [&](std::size_t d, std::string label) {
    std::vector<std::string> held;
    segment.for_each_term([&](std::string_view term, const store::TermPosting& p) {
      if (p.document == d) held.push_back(std::string(term) + "=" + std::to_string(p.count));
    });
    if (held.empty() && segment.document_length(d) == 0) return;
    out += label + "(" + std::to_string(segment.document_length(d)) + "):";
    for (const auto& h : held) out += " " + h;
    out += "; ";
  };
  for (std::size_t s = first; s < last; ++s) document(s, std::string(segment.symbol(s).name));
  document(segment.symbol_count() + f->index, "file");
  return out;
}

// The design's documents, made as the file is indexed: a parsed file's by definition, a text
// file's as one; a binary or a file too large to parse has none.
TEST(Indexer, IndexesTheWordsOfEveryFileItReads) {
  World w;
  w.files.put(kRoot + "/net/retry.cpp", "// Backs off.\nint next_delay() { return 1; }\n");
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  EXPECT_EQ(words_of(w.store, "net/retry.cpp"), "next_delay(24): back=3 delay=9 next=9 off=3; file(10): net=2 retry=8; ");
  EXPECT_EQ(words_of(w.store, "notes.txt"), "file(10): not=8 plain=1 word=1; ");
  EXPECT_EQ(words_of(w.store, "main.cpp"), "main(9): main=9; file(8): main=8; ");
  EXPECT_EQ(words_of(w.store, "logo.png"), "");
  EXPECT_EQ(words_of(w.store, "big.c"), "");
}

TEST(Indexer, AChangedOrRemovedFileLeavesNoStaleTrigrams) {
  World w;
  w.indexer.refresh(kRoot, w.options);
  w.files.put(kRoot + "/notes.txt", "other text\n");
  w.files.erase(kRoot + "/main.cpp");
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  EXPECT_TRUE(holding(w.store, "wor").empty());
  EXPECT_TRUE(holding(w.store, "mai").empty());
  EXPECT_EQ(holding(w.store, "oth"), (std::vector<std::string>{"notes.txt"}));
  EXPECT_EQ(holding(w.store, "pra"), (std::vector<std::string>{"util.h"}));  // from the first segment
  // Compaction folds the segments and keeps what each live file holds.
  ASSERT_EQ(w.store.compact(1, std::chrono::milliseconds(100)), store::Outcome::published);
  EXPECT_EQ(w.store.snapshot()->segments().size(), 1u);
  EXPECT_EQ(holding(w.store, "oth"), (std::vector<std::string>{"notes.txt"}));
  EXPECT_EQ(holding(w.store, "pra"), (std::vector<std::string>{"util.h"}));
  EXPECT_TRUE(holding(w.store, "wor").empty());
  EXPECT_TRUE(holding(w.store, "mai").empty());
}

// The design: a file that leaves the set leaves the cache at the next fold, below the bound too.
TEST(Indexer, ARemovedFileLeavesTheCacheAtTheNextFold) {
  World w;
  w.files.put(kRoot + "/private.txt", "zanzibarquokka\n");
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  w.files.erase(kRoot + "/private.txt");
  ASSERT_TRUE(w.indexer.refresh(kRoot, w.options).ok);
  ASSERT_EQ(w.store.compact(8, std::chrono::milliseconds(100)), store::Outcome::published);
  for (const auto& entry : w.files.list(kStore)) {
    const std::string bytes = w.files.bytes_of(kStore + "/" + entry.name);
    EXPECT_EQ(bytes.find("private.txt"), std::string::npos) << entry.name;
    EXPECT_EQ(bytes.find("zanzibarquokka"), std::string::npos) << entry.name;
  }
  // With nothing removed since, the bound holds again.
  EXPECT_EQ(w.store.compact(8, std::chrono::milliseconds(100)), store::Outcome::nothing_to_do);
}

TEST(Indexer, PublishesOnlyTheChangesAndTheRemovals) {
  World w;
  w.indexer.refresh(kRoot, w.options);
  w.files.put(kRoot + "/notes.txt", "other words\n");
  w.files.erase(kRoot + "/logo.png");
  const IndexReport report = w.indexer.refresh(kRoot, w.options);
  ASSERT_TRUE(report.ok) << report.error;
  EXPECT_EQ(report.changed, 1u);
  EXPECT_EQ(report.removed, 1u);
  EXPECT_EQ(w.record("logo.png"), nullptr);
  EXPECT_EQ(w.record("notes.txt")->hash, core::content_hash("other words\n"));
  EXPECT_EQ(w.store.snapshot()->segments().size(), 2u);
  EXPECT_EQ(w.store.snapshot()->segments()[1].file_count(), 2u);
}

TEST(Indexer, TouchingAFileUpdatesItsMetadata) {
  World w;
  w.indexer.refresh(kRoot, w.options);
  w.files.put(kRoot + "/notes.txt", "plain words\n");  // same bytes, new mtime
  const IndexReport report = w.indexer.refresh(kRoot, w.options);
  EXPECT_EQ(report.changed, 1u);
  EXPECT_EQ(w.indexer.refresh(kRoot, w.options).outcome, store::Outcome::nothing_to_do);
}

TEST(Indexer, AListedPathThatIsNotAFileIsSkipped) {
  World w;
  w.files.make_directories(kRoot + "/.git");
  w.files.make_directories(kRoot + "/submodule");
  w.process.answer("git ls-files -z --cached --others --exclude-standard", std::string("main.cpp\0submodule\0deleted.c\0", 28));
  const IndexReport report = w.indexer.refresh(kRoot, w.options);
  ASSERT_TRUE(report.ok) << report.error;
  EXPECT_EQ(w.store.snapshot()->file_count(), 1u);
  EXPECT_NE(w.record("main.cpp"), nullptr);
}

TEST(Indexer, AFileSetErrorWritesNothing) {
  World w;
  w.options.file_set.max_files = 2;
  const IndexReport report = w.indexer.refresh(kRoot, w.options);
  EXPECT_FALSE(report.ok);
  EXPECT_NE(report.error.find("config.yaml"), std::string::npos);
  EXPECT_EQ(w.files.writes(), 0u);
}

TEST(Indexer, BusyWhenTheLockIsHeld) {
  World w;
  w.files.hold_lock(kStore + "/lock", true);
  const IndexReport report = w.indexer.refresh(kRoot, w.options);
  EXPECT_FALSE(report.ok);
  EXPECT_EQ(report.outcome, store::Outcome::busy);
  EXPECT_NE(report.error.find("lock"), std::string::npos);
}

TEST(Config, ReadsEveryKey) {
  std::string error;
  const auto config = parse_config(
      "exclude: [vendor]\n"
      "max_files: 5000\n"
      "roots:\n"
      "  /w/big:\n"
      "    exclude: [third_party, build/fetch]\n",
      error);
  ASSERT_TRUE(config) << error;
  EXPECT_EQ(config->max_files, 5000u);
  EXPECT_EQ(config->exclusions_for("/w/big"), (std::vector<std::string>{"vendor", "third_party", "build/fetch"}));
  EXPECT_EQ(config->exclusions_for("/w/other"), (std::vector<std::string>{"vendor"}));
}

TEST(Config, ReadsWhereRootsMayLieAndTheTreesByName) {
  std::string error;
  const auto config = parse_config(
      "allow: [/w/devroot, /w/notes]\n"
      "trees:\n"
      "  dannan-include: /usr/include/dannan\n"
      "  big: /w/devroot/big\n",
      error);
  ASSERT_TRUE(config) << error;
  EXPECT_EQ(config->allow, (std::vector<std::string>{"/w/devroot", "/w/notes"}));
  EXPECT_EQ(config->trees, (std::map<std::string, std::string>{{"big", "/w/devroot/big"}, {"dannan-include", "/usr/include/dannan"}}));
}

TEST(Config, RefusesARelativeAllowOrTreeAndANameWithASlash) {
  std::string error;
  EXPECT_FALSE(parse_config("allow: [devroot]\n", error));
  EXPECT_NE(error.find("allow"), std::string::npos) << error;
  EXPECT_FALSE(parse_config("allow: /w\n", error));
  EXPECT_FALSE(parse_config("trees:\n  big: src/big\n", error));
  EXPECT_NE(error.find("big"), std::string::npos) << error;
  EXPECT_FALSE(parse_config("trees:\n  a/b: /w/big\n", error));
  EXPECT_FALSE(parse_config("trees: [/w/big]\n", error));
}

TEST(Config, EmptyIsEmpty) {
  std::string error;
  const auto config = parse_config("", error);
  ASSERT_TRUE(config) << error;
  EXPECT_TRUE(config->exclude.empty());
  EXPECT_FALSE(config->max_files);
}

TEST(Config, RefusesWhatItDoesNotKnow) {
  std::string error;
  EXPECT_FALSE(parse_config("exclud: [x]\n", error));
  EXPECT_NE(error.find("unknown key exclud"), std::string::npos) << error;
  EXPECT_FALSE(parse_config("exclude: vendor\n", error));
  EXPECT_FALSE(parse_config("max_files: -3\n", error));
  EXPECT_FALSE(parse_config("roots:\n  /w:\n    include: [x]\n", error));
  EXPECT_FALSE(parse_config("[1, 2", error));
  EXPECT_FALSE(parse_config("- a\n- b\n", error));
}

}  // namespace
}  // namespace argus::index

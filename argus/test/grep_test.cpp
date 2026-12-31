//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/grep.h"

#include <gtest/gtest.h>

#include "argus/index/indexer.h"
#include "argus/lang/parser.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::query {
namespace {

const std::string kRoot = "/w/r";

struct World {
  test::FakeFiles files;
  test::FakeProcess process;
  test::CaptureLog log;
  index::FileSet file_set{files, process};
  store::Store store{files, "/cache/argus/r", kRoot};
  lang::Parser parser;
  test::InlineExecutor executor;
  index::Indexer indexer{
      files, file_set, store, executor, [this](std::size_t, core::Language l, std::string_view s) { return parser.parse(l, s); }, port::Logger(log, "index")};

  World() {
    files.put(kRoot + "/a.cpp", "int foo();\nint bar();\nfoo();\n");
    files.put(kRoot + "/b.txt", "foo bar\r\nFOO\r\n");
    files.put(kRoot + "/c.png", std::string("\x89PNG\r\n\x1a\nfoo\0", 12));
    files.put(kRoot + "/sub/d.py", "x = 1\nfoo = 2\n");
  }

  GrepOutcome run(GrepRequest request) {
    const auto report = indexer.refresh(kRoot, {});
    EXPECT_TRUE(report.ok) << report.error;
    const auto snapshot = store.snapshot();
    return grep(files, kRoot, *snapshot, request);
  }
};

TEST(Grep, GroupsMatchesByFileInPathOrder) {
  World w;
  const auto out = w.run({.pattern = "foo"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "4 matches in 3 files\n"
            "a.cpp\n"
            "  1: int foo();\n"
            "  3: foo();\n"
            "b.txt\n"
            "  1: foo bar\n"
            "sub/d.py\n"
            "  2: foo = 2\n");
  EXPECT_EQ(out.matches, 4u);
  EXPECT_EQ(out.files, 3u);
}

TEST(Grep, ReadsOnlyTheFilesThePlanAdmits) {
  World w;
  auto out = w.run({.pattern = "bar\\(\\)"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.searched, 1u);  // only a.cpp holds bar and ar(
  EXPECT_EQ(out.text, "1 match in 1 file\na.cpp\n  2: int bar();\n");
  out = w.run({.pattern = "^.$"});
  EXPECT_EQ(out.searched, 3u);  // every text file, never the binary one
}

TEST(Grep, FindsAndShowsTextThatIsNotUtf8) {
  World w;
  w.files.put(kRoot + "/e.qbk", "caf\xe9 foo\n");
  const auto out = w.run({.pattern = "foo", .paths = {"e.qbk"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "1 match in 1 file\ne.qbk\n  1: caf\\xe9 foo\n");
}

TEST(Grep, FindingNothingSucceedsWithAnEmptyAnswer) {
  World w;
  const auto out = w.run({.pattern = "zzz"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no matches\n");
  EXPECT_EQ(out.matches, 0u);
}

// A path that matches no file is said, so that a wrong path is not read as an absent pattern
// (Ilmarinen: a glob that missed the file the type was in).
TEST(Grep, SaysWhichPathsMatchNoFile) {
  World w;
  auto out = w.run({.pattern = "zzz", .paths = {"src/router*", "a.cpp", "nowhere/**"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no matches; no file matches src/router*, nowhere/**\n");
  out = w.run({.pattern = "zzz", .paths = {"a.cpp", "sub"}});
  EXPECT_EQ(out.text, "no matches\n");
}

// The design: `\|` is a literal bar, as in ERE; when that finds nothing, the pattern is read again
// with `\|` as alternation, as GNU grep's basic syntax reads it, and the answer says so.
TEST(Grep, ReadsABasicAlternationWhenTheLiteralFindsNothing) {
  World w;
  auto out = w.run({.pattern = "foo\\|bar"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_TRUE(out.fallback);
  EXPECT_EQ(out.matches, 5u);
  EXPECT_EQ(out.text.substr(0, out.text.find('\n')), "no matches for a literal |; read \\| as alternation: 5 matches in 3 files");
  // A literal bar that matches keeps its meaning.
  w.files.put(kRoot + "/e.txt", "foo|bar\n");
  out = w.run({.pattern = "foo\\|bar"});
  EXPECT_FALSE(out.fallback);
  EXPECT_EQ(out.text, "1 match in 1 file\ne.txt\n  1: foo|bar\n");
  // An escaped backslash before a bar is no `\|`; nor is a string searched for as it is.
  out = w.run({.pattern = "zzz\\\\|qqq"});
  EXPECT_FALSE(out.fallback);
  out = w.run({.pattern = "zzz\\|foo", .literal = true});
  EXPECT_FALSE(out.fallback);
  EXPECT_EQ(out.text, "no matches\n");
  // Still nothing: the answer is the plain one.
  out = w.run({.pattern = "zzz\\|qqq"});
  EXPECT_FALSE(out.fallback);
  EXPECT_EQ(out.text, "no matches\n");
}

TEST(Grep, SaysWhyItCannotSearch) {
  World w;
  const auto out = w.run({.pattern = "foo("});
  EXPECT_FALSE(out.ok);
  EXPECT_EQ(out.error, "cannot parse the pattern: missing ) at byte 4");
}

TEST(Grep, FoldsCaseAndTakesLiterals) {
  World w;
  auto out = w.run({.pattern = "foo", .ignore_case = true, .paths = {"b.txt"}});
  EXPECT_EQ(out.text, "2 matches in 1 file\nb.txt\n  1: foo bar\n  2: FOO\n");
  out = w.run({.pattern = "t foo(", .literal = true});
  EXPECT_EQ(out.text, "1 match in 1 file\na.cpp\n  1: int foo();\n");
}

TEST(Grep, FiltersByPathAndLanguage) {
  World w;
  EXPECT_EQ(w.run({.pattern = "foo", .paths = {"sub"}}).text, "1 match in 1 file\nsub/d.py\n  2: foo = 2\n");
  EXPECT_EQ(w.run({.pattern = "foo", .paths = {"sub/"}}).files, 1u);
  EXPECT_EQ(w.run({.pattern = "foo", .paths = {"su"}}).files, 0u);  // a prefix is a whole directory or file
  EXPECT_EQ(w.run({.pattern = "foo", .paths = {"*.txt"}}).files, 1u);
  EXPECT_EQ(w.run({.pattern = "foo", .paths = {"*.py"}}).files, 0u);  // * stays within a directory
  EXPECT_EQ(w.run({.pattern = "foo", .paths = {"**/*.py"}}).files, 1u);
  EXPECT_EQ(w.run({.pattern = "foo", .paths = {"*.txt", "a.*"}}).files, 2u);
  EXPECT_EQ(w.run({.pattern = "foo", .languages = {core::Language::python}}).text, "1 match in 1 file\nsub/d.py\n  2: foo = 2\n");
}

// A hit in the comment above a definition is labelled with the definition the comment documents,
// as show and brief attach it, not the one around both (69, Tenkai's ServerFinder.own).
TEST(Grep, LabelsADocCommentWithWhatItDocuments) {
  World w;
  w.files.put(kRoot + "/lib/finder.ts",
              "export class Finder {\n"
              "  /** The page's own host, as wss:// */\n"
              "  own(): string {\n"
              "    return 'wss://'\n"
              "  }\n"
              "}\n");
  const auto out = w.run({.pattern = "wss://", .paths = {"lib"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "2 matches in 1 file\nlib/finder.ts\n  2: Finder.own    /** The page's own host, as wss:// */\n"
            "  4: Finder.own      return 'wss://'\n")
      << out.text;
}

// Where a file has structure, each hit names the innermost definition holding it, less its
// namespaces; a definition does not hold its own first line, and a namespace labels nothing.
TEST(Grep, LabelsEachHitWithItsEnclosingDefinition) {
  World w;
  w.files.put(kRoot + "/net/session.cpp",
              "namespace net {\nclass Session {\n public:\n  bool open(const char* peer) {\n    return peer != nullptr;\n  }\n  int fd = 0;\n};\nint "
              "peer_count() {\n  return 1;  // peer\n}\n}  // namespace net\n// peer at the end\n");
  auto out = w.run({.pattern = "peer", .paths = {"net"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "5 matches in 1 file\nnet/session.cpp\n   4: Session          bool open(const char* peer) {\n   5: Session::open      return peer != nullptr;\n   "
            "9:                int peer_count() {\n  10: peer_count       return 1;  // peer\n  13:                // peer at the end\n");
  out = w.run({.pattern = "nullptr", .paths = {"net"}, .context = 1});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 match in 1 file\nnet/session.cpp\n  4-                  bool open(const char* peer) {\n  5: Session::open      return peer != nullptr;\n  6-    "
            "              }\n");
}

TEST(Grep, ShowsContextAndSeparatesItsRuns) {
  World w;
  w.files.put(kRoot + "/e.txt", "1\n2\nhit\n4\n5\n6\n7\nhit\n9\n10\nhit\n");
  const auto out = w.run({.pattern = "hit", .context = 1});
  EXPECT_EQ(out.text,
            "3 matches in 1 file\n"
            "e.txt\n"
            "   2- 2\n"
            "   3: hit\n"
            "   4- 4\n"
            "  --\n"
            "   7- 7\n"
            "   8: hit\n"
            "   9- 9\n"
            "  10- 10\n"
            "  11: hit\n");
}

// Context on one side, as grep's -B and -A give it; each overrides the context on its side (Dagda).
TEST(Grep, ShowsContextOnOneSide) {
  World w;
  w.files.put(kRoot + "/e.txt", "1\n2\nhit\n4\n5\n6\n7\nhit\n9\n10\nhit\n");
  auto out = w.run({.pattern = "hit", .before = 1});
  EXPECT_EQ(out.text,
            "3 matches in 1 file\n"
            "e.txt\n"
            "   2- 2\n"
            "   3: hit\n"
            "  --\n"
            "   7- 7\n"
            "   8: hit\n"
            "  --\n"
            "  10- 10\n"
            "  11: hit\n");
  out = w.run({.pattern = "hit", .after = 2});
  EXPECT_EQ(out.text,
            "3 matches in 1 file\n"
            "e.txt\n"
            "   3: hit\n"
            "   4- 4\n"
            "   5- 5\n"
            "  --\n"
            "   8: hit\n"
            "   9- 9\n"
            "  10- 10\n"
            "  11: hit\n");
  out = w.run({.pattern = "hit", .context = 1, .after = 0});
  EXPECT_EQ(out.text,
            "3 matches in 1 file\n"
            "e.txt\n"
            "   2- 2\n"
            "   3: hit\n"
            "  --\n"
            "   7- 7\n"
            "   8: hit\n"
            "  --\n"
            "  10- 10\n"
            "  11: hit\n");
}

TEST(Grep, CutsAnswersAtTheBudgetAndCountsTheRest) {
  World w;
  std::string many;
  for (int i = 0; i < 200; ++i) many += "match line " + std::to_string(i) + "\n";
  w.files.put(kRoot + "/many.txt", many);
  const auto out = w.run({.pattern = "match", .budget = 50});
  ASSERT_TRUE(out.ok);
  EXPECT_EQ(out.matches, 200u);
  EXPECT_LE(out.text.size(), 50u * 4 + 120);
  EXPECT_TRUE(out.text.starts_with("200 matches in 1 file\nmany.txt\n")) << out.text;
  const auto note = out.text.substr(out.text.rfind("..."));
  EXPECT_TRUE(note.ends_with(" more not shown; narrow with a path, a language or a longer pattern or raise budget\n")) << note;
}

TEST(Grep, CutsLongLinesOnARuneBoundary) {
  World w;
  std::string line = "needle ";
  while (line.size() < 239) line += "x";
  line += "\xc3\xa9\xc3\xa9 tail";
  w.files.put(kRoot + "/long.txt", line + "\n");
  const auto out = w.run({.pattern = "needle"});
  EXPECT_EQ(out.text, "1 match in 1 file\nlong.txt\n  1: " + line.substr(0, 239) + " ...\n");
}

TEST(Grep, ResolvesPathsGivenWhereTheCommandRuns) {
  EXPECT_EQ(relative_filter("/w/r", "/w/r", "a.cpp"), "a.cpp");
  EXPECT_EQ(relative_filter("/w/r", "/w/r", "."), "");
  EXPECT_EQ(relative_filter("/w/r", "/w/r/sub", "x.py"), "sub/x.py");
  EXPECT_EQ(relative_filter("/w/r", "/w/r/sub", "./x.py"), "sub/x.py");
  EXPECT_EQ(relative_filter("/w/r", "/w/r/sub", "."), "sub");
  EXPECT_EQ(relative_filter("/w/r", "/w/r/sub", ".."), "");
  EXPECT_EQ(relative_filter("/w/r", "/w/r/sub", "../a.cpp"), "a.cpp");
  EXPECT_EQ(relative_filter("/w/r", "/w/r/sub", "deep/"), "sub/deep");
  EXPECT_EQ(relative_filter("/w/r", "/w/r/sub", "*.py"), "sub/*.py");
  EXPECT_EQ(relative_filter("/w/r", "/elsewhere", "/w/r/a.cpp"), "a.cpp");
  EXPECT_EQ(relative_filter("/w/r", "/w/r", "/w/r"), "");
  EXPECT_EQ(relative_filter("/w/r", "/w/r", "/w/rx/a.cpp"), std::nullopt);
  EXPECT_EQ(relative_filter("/w/r", "/w/r/sub", "../.."), std::nullopt);
  EXPECT_EQ(relative_filter("/w/r", "/w/r", "/elsewhere"), std::nullopt);
}

// The project's own code first, then its tests, then vendored code, each in path order.
TEST(Grep, ListsOwnCodeBeforeTestsAndVendoredCode) {
  World w;
  w.files.put(kRoot + "/tests/a.txt", "foo\n");
  w.files.put(kRoot + "/third_party/lib/x.txt", "foo\n");
  w.files.put(kRoot + "/zed.txt", "foo\n");
  const auto out = w.run({.pattern = "foo"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "7 matches in 6 files\n"
            "a.cpp\n"
            "  1: int foo();\n"
            "  3: foo();\n"
            "b.txt\n"
            "  1: foo bar\n"
            "sub/d.py\n"
            "  2: foo = 2\n"
            "zed.txt\n"
            "  1: foo\n"
            "tests/a.txt\n"
            "  1: foo\n"
            "third_party/lib/x.txt\n"
            "  1: foo\n");
}

// A cut that falls only on tests says so.
TEST(Grep, SaysWhereTheMatchesItCutStand) {
  World w;
  std::string many;
  for (int i = 0; i < 200; ++i) many += "foo line " + std::to_string(i) + "\n";
  w.files.put(kRoot + "/a_test.txt", many);
  const auto out = w.run({.pattern = "foo", .budget = 50});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.matches, 204u);
  EXPECT_TRUE(out.text.starts_with("204 matches in 4 files\na.cpp\n  1: int foo();\n  3: foo();\nb.txt\n  1: foo bar\nsub/d.py\n  2: foo = 2\na_test.txt\n"))
      << out.text;
  EXPECT_TRUE(out.text.ends_with(" more not shown, all in tests; narrow with a path, a language or a longer pattern or raise budget\n")) << out.text;
}

}  // namespace
}  // namespace argus::query

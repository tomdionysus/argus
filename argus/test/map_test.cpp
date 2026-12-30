//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/map.h"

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
    files.put(kRoot + "/net/session.h",
              "namespace net {\n"
              "class Session {\n"
              " public:\n"
              "  explicit Session(int fd);\n"
              "  bool open(const char* peer);\n"
              "\n"
              " private:\n"
              "  int _fd = -1;\n"
              "};\n"
              "int count();\n"
              "}  // namespace net\n");
    files.put(kRoot + "/notes.txt", "plain words\n");
    files.put(kRoot + "/logo.png", std::string("\x89PNG\r\n\x1a\n\0\0", 10));
    files.put(kRoot + "/empty.cpp", "// nothing defined here\n");
    std::string wide = "struct Wide {\n";
    for (int i = 0; i < 40; ++i) wide += "  int field_with_a_long_name_" + std::to_string(i) + ";\n";
    wide += "};\nstruct Other {\n  int x;\n};\n";
    files.put(kRoot + "/wide.h", wide);
  }

  MapOutcome run(MapRequest request) {
    index::IndexOptions options;
    options.max_parse_bytes = 1 << 20;
    const auto report = indexer.refresh(kRoot, options);
    EXPECT_TRUE(report.ok) << report.error;
    return map(files, kRoot, *store.snapshot(), request);
  }
};

// A file's outline: each definition with its line span and signature, nested under what encloses it.
TEST(Map, OutlinesAFile) {
  World w;
  const auto out = w.run({.path = "net/session.h"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.symbols, 6u);
  EXPECT_EQ(out.text,
            "net/session.h: cpp, 6 symbols\n"
            "  1-11  namespace net\n"
            "  2-9     class Session\n"
            "  4         explicit Session(int fd)\n"
            "  5         bool open(const char* peer)\n"
            "  8         int _fd = -1\n"
            "  10      int count()\n");
}

// A file with no structure says what it is; one with structure but no definitions says so.
TEST(Map, SaysWhatAFileWithoutAnOutlineIs) {
  World w;
  auto out = w.run({.path = "notes.txt"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "notes.txt: text, no outline; grep searches it\n");
  out = w.run({.path = "logo.png"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "logo.png: binary, not searched\n");
  out = w.run({.path = "empty.cpp"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "empty.cpp: cpp, no definitions\n");
}

// A path the index does not hold cannot be outlined, and the error says why.
TEST(Map, RefusesAFileItDoesNotHold) {
  World w;
  const auto out = w.run({.path = "missing.h"});
  EXPECT_FALSE(out.ok);
  EXPECT_NE(out.error.find("missing.h"), std::string::npos);
}

// Over its budget, an outline keeps the levels that fit, so the file's shape survives, and counts
// the rest.
TEST(Map, KeepsTheOuterLevelsWhenCut) {
  World w;
  const auto out = w.run({.path = "wide.h", .budget = 100});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "wide.h: cpp, 43 symbols\n"
            "  1-42   struct Wide\n"
            "  43-45  struct Other\n"
            "... 41 more not shown; narrow with show of a symbol or raise budget\n");
}

// A tree for the maps of a directory and of the project.
struct Tree {
  test::FakeFiles files;
  test::FakeProcess process;
  test::CaptureLog log;
  index::FileSet file_set{files, process};
  store::Store store{files, "/cache/argus/r", kRoot};
  lang::Parser parser;
  test::InlineExecutor executor;
  index::Indexer indexer{
      files, file_set, store, executor, [this](std::size_t, core::Language l, std::string_view s) { return parser.parse(l, s); }, port::Logger(log, "index")};

  Tree() {
    files.put(kRoot + "/lib/net/session.h", "struct Session {\n  int fd;\n};\nint open_session(struct Session* s);\n");
    files.put(kRoot + "/lib/net/session.c", "int open_session(struct Session* s) { return s->fd; }\n");
    files.put(kRoot + "/lib/net/dialer.c", "int dial(struct Session* s) { return open_session(s); }\n");
    files.put(kRoot + "/lib/util/clock.h", "long now_ms(void);\n");
    files.put(kRoot + "/app/main.c", "int main(void) { open_session(0); return (int)now_ms(); }\n");
    files.put(kRoot + "/README.md", "# Guide\n\n## Build\n");
    files.put(kRoot + "/notes.txt", "plain words\n");
    files.put(kRoot + "/logo.png", std::string("\x89PNG\r\n\x1a\n\0\0", 10));
  }

  MapOutcome run(MapRequest request) {
    index::IndexOptions options;
    options.max_parse_bytes = 1 << 20;
    const auto report = indexer.refresh(kRoot, options);
    EXPECT_TRUE(report.ok) << report.error;
    return map(files, kRoot, *store.snapshot(), request);
  }
};

// The project: its files by language, then its tree, each directory with its file count and each
// file with its language, and both with their principal symbols, those the most files use first.
TEST(Map, MapsTheProject) {
  Tree t;
  const auto out = t.run({.path = ""});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.symbols, 9u);
  EXPECT_EQ(out.text,
            "./: 8 files (c 5, binary 1, markdown 1, text 1), 9 symbols\n"
            "  app/           1 file: main\n"
            "    main.c       c, 1 symbol: main\n"
            "  lib/           4 files: Session, open_session, now_ms, dial\n"
            "    net/         3 files: Session, open_session, dial\n"
            "      dialer.c   c, 1 symbol: dial\n"
            "      session.c  c, 1 symbol: open_session\n"
            "      session.h  c, 3 symbols: Session, open_session\n"
            "    util/        1 file: now_ms\n"
            "      clock.h    c, 1 symbol: now_ms\n"
            "  README.md      markdown, 2 symbols\n"
            "  logo.png       binary\n"
            "  notes.txt      text\n");
}

constexpr const char* kLlms =
    "project:\n"
    "  name: Lib\n"
    "  kind: library\n"
    "  version: \"1.0\"\n"
    "  description: >-\n"
    "    Sessions and\n"
    "    clocks.\n"
    "components:\n"
    "  - name: Network\n"
    "    path: ./lib/net/\n"
    "    description: Sessions and dialling.\n"
    "  - name: Entry\n"
    "    path: app/main.c\n"
    "  - name: Gone\n"
    "    path: tools/\n"
    "    description: Nothing yet.\n"
    "  - name: Outside\n"
    "    path: ../elsewhere\n";

std::vector<std::string> lines_of(const std::string& text) {
  std::vector<std::string> out;
  for (std::size_t at = 0; at < text.size();) {
    const std::size_t end = text.find('\n', at);
    out.push_back(text.substr(at, end - at));
    at = end == std::string::npos ? text.size() : end + 1;
  }
  return out;
}

// The design's "map of a project": the project line and its components from LLMS.yaml, then the
// tree with each component marked.
TEST(Map, MapsTheProjectFromItsLlmsYaml) {
  Tree t;
  t.files.put(kRoot + "/LLMS.yaml", kLlms);
  const auto out = t.run({.path = ""});
  ASSERT_TRUE(out.ok) << out.error;
  const auto lines = lines_of(out.text);
  ASSERT_GT(lines.size(), 8u) << out.text;
  EXPECT_EQ(lines[0], "Lib (library, 1.0): Sessions and clocks.") << out.text;
  EXPECT_EQ(lines[1], "components, from LLMS.yaml:");
  EXPECT_EQ(lines[2], "  lib/net/      Network: Sessions and dialling.");
  EXPECT_EQ(lines[3], "  app/main.c    Entry");
  EXPECT_EQ(lines[4], "  tools/        Gone: Nothing yet. (nothing indexed there)");
  EXPECT_EQ(lines[5], "  ../elsewhere  Outside (outside the project)");
  EXPECT_EQ(lines[6].rfind("./: 9 files (", 0), 0u) << out.text;
  EXPECT_NE(out.text.find("\n    net/         3 files: Session, open_session, dial  [Network]\n"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("\n    main.c       c, 1 symbol: main  [Entry]\n"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("\n  lib/           4 files: Session, open_session, now_ms, dial\n"), std::string::npos) << out.text;
}

// Without a name there is no project line; the brackets hold what the file gives.
TEST(Map, SaysOnlyWhatTheLlmsYamlHolds) {
  Tree t;
  t.files.put(kRoot + "/LLMS.yaml", "project:\n  status: alpha\n  description: Small.\n");
  auto lines = lines_of(t.run({.path = ""}).text);
  EXPECT_EQ(lines[0].rfind("./: ", 0), 0u) << lines[0];
  t.files.put(kRoot + "/LLMS.yaml", "project:\n  name: Lib\n  status: alpha\n");
  lines = lines_of(t.run({.path = ""}).text);
  EXPECT_EQ(lines[0], "Lib (alpha)");
  EXPECT_EQ(lines[1].rfind("./: ", 0), 0u) << lines[1];
}

// A file it cannot read is one line, and the tree follows: the map is still an answer.
TEST(Map, SaysWhenItCannotReadTheLlmsYaml) {
  Tree t;
  t.files.put(kRoot + "/LLMS.yaml", "- a list\n");
  const auto out = t.run({.path = ""});
  ASSERT_TRUE(out.ok) << out.error;
  const auto lines = lines_of(out.text);
  EXPECT_EQ(lines[0], "LLMS.yaml: not read: not a mapping");
  EXPECT_EQ(lines[1].rfind("./: 9 files (", 0), 0u) << out.text;
}

// Only the root's LLMS.yaml is the project's.
TEST(Map, ReadsOnlyTheRootsLlmsYaml) {
  Tree t;
  t.files.put(kRoot + "/lib/LLMS.yaml", kLlms);
  const auto lines = lines_of(t.run({.path = ""}).text);
  EXPECT_EQ(lines[0].rfind("./: 9 files (", 0), 0u) << lines[0];
}

// A directory that is a component names it after its heading.
TEST(Map, MapsAComponentWithItsLine) {
  Tree t;
  t.files.put(kRoot + "/LLMS.yaml", kLlms);
  auto out = t.run({.path = "lib/net"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "lib/net/: 3 files (c 3), 5 symbols\n"
            "component Network, from LLMS.yaml: Sessions and dialling.\n"
            "  dialer.c   c, 1 symbol: dial\n"
            "  session.c  c, 1 symbol: open_session\n"
            "  session.h  c, 3 symbols: Session, open_session\n");
  out = t.run({.path = "lib/util"});
  EXPECT_EQ(lines_of(out.text)[1].rfind("  clock.h", 0), 0u) << out.text;
}

// Over its budget the components stay, and the tree is cut as before.
TEST(Map, KeepsTheComponentsWhenCut) {
  Tree t;
  t.files.put(kRoot + "/LLMS.yaml", kLlms);
  const auto out = t.run({.path = "", .budget = 90});
  ASSERT_TRUE(out.ok) << out.error;
  const auto lines = lines_of(out.text);
  ASSERT_GT(lines.size(), 7u) << out.text;
  EXPECT_EQ(lines[5], "  ../elsewhere  Outside (outside the project)") << out.text;
  EXPECT_EQ(out.text.find("session.h"), std::string::npos) << out.text;
}

// A directory is the same tree from there down.
TEST(Map, MapsADirectory) {
  Tree t;
  const auto out = t.run({.path = "lib/net"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "lib/net/: 3 files (c 3), 5 symbols\n"
            "  dialer.c   c, 1 symbol: dial\n"
            "  session.c  c, 1 symbol: open_session\n"
            "  session.h  c, 3 symbols: Session, open_session\n");
}

// Over its budget, the tree gives up its deepest files first, then the rest of its files, then its
// deepest directories, and counts what it left out.
TEST(Map, KeepsTheDirectoriesWhenCut) {
  Tree t;
  auto out = t.run({.path = "", .budget = 100});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "./: 8 files (c 5, binary 1, markdown 1, text 1), 9 symbols\n"
            "  app/       1 file: main\n"
            "    main.c   c, 1 symbol: main\n"
            "  lib/       4 files: Session, open_session, now_ms, dial\n"
            "    net/     3 files: Session, open_session, dial\n"
            "    util/    1 file: now_ms\n"
            "  README.md  markdown, 2 symbols\n"
            "  logo.png   binary\n"
            "  notes.txt  text\n"
            "... 4 more not shown; narrow with map of a subdirectory or raise budget\n");
  out = t.run({.path = "", .budget = 60});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "./: 8 files (c 5, binary 1, markdown 1, text 1), 9 symbols\n"
            "  app/     1 file: main\n"
            "  lib/     4 files: Session, open_session, now_ms, dial\n"
            "    net/   3 files: Session, open_session, dial\n"
            "    util/  1 file: now_ms\n"
            "... 8 more not shown; narrow with map of a subdirectory or raise budget\n");
  out = t.run({.path = "", .budget = 50});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "./: 8 files (c 5, binary 1, markdown 1, text 1), 9 symbols\n"
            "  app/  1 file: main\n"
            "  lib/  4 files: Session, open_session, now_ms, dial\n"
            "... 10 more not shown; narrow with map of a subdirectory or raise budget\n");
}

// When even the top level passes the budget, it is cut in order rather than left out.
TEST(Map, CutsTheTopLevelInOrder) {
  Tree t;
  for (int i = 0; i < 20; ++i) t.files.put(kRoot + "/many/f" + std::to_string(i) + ".c", "int f" + std::to_string(i) + "(void);\n");
  const auto out = t.run({.path = "many", .budget = 50});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "many/: 20 files (c 20), 20 symbols\n"
            "  f0.c   c, 1 symbol: f0\n"
            "  f1.c   c, 1 symbol: f1\n"
            "  f10.c  c, 1 symbol: f10\n"
            "  f11.c  c, 1 symbol: f11\n"
            "  f12.c  c, 1 symbol: f12\n"
            "  f13.c  c, 1 symbol: f13\n"
            "... 14 more not shown; narrow with map of a subdirectory or raise budget\n");
}

// A method is known by its class, wherever it is defined.
TEST(Map, MethodsAreKnownByTheirClass) {
  Tree t;
  t.files.put(kRoot + "/oo/peer.cpp", "class Peer {\n public:\n  void open();\n};\nvoid Peer::open() {}\nint helper() { return 0; }\n");
  const auto out = t.run({.path = "oo"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find("peer.cpp  cpp, 4 symbols: Peer, helper\n"), std::string::npos) << out.text;
}

// Types come first, then functions, then values, whatever their uses: a value's name is the
// likeliest to be met by chance.
TEST(Map, TypesComeBeforeFunctionsAndValues) {
  Tree t;
  t.files.put(kRoot + "/tiers/r.c", "int counter;\nint bump(void) { return counter++; }\nstruct Box { int v; };\n");
  t.files.put(kRoot + "/tiers/u1.c", "int u1(struct Box* b) { return counter + bump(); }\n");
  t.files.put(kRoot + "/tiers/u2.c", "int u2(void) { return counter + bump(); }\n");
  t.files.put(kRoot + "/tiers/u3.c", "int u3(void) { return counter; }\n");
  const auto out = t.run({.path = "tiers/r.c"});
  ASSERT_TRUE(out.ok) << out.error;
  const auto dir = t.run({.path = "tiers"});
  ASSERT_TRUE(dir.ok) << dir.error;
  EXPECT_NE(dir.text.find("r.c   c, 4 symbols: Box, bump, counter\n"), std::string::npos) << out.text << dir.text;
}

// A directory the index holds nothing under cannot be mapped, and the error says so.
TEST(Map, RefusesADirectoryItHoldsNothingUnder) {
  Tree t;
  const auto out = t.run({.path = "lib/none"});
  EXPECT_FALSE(out.ok);
  EXPECT_NE(out.error.find("lib/none"), std::string::npos);
}

// A vendored tree is one line, its files counted and its directories named, so that the map is
// spent on the project's own code. Its names do not stand for the directory that holds it.
TEST(Map, AVendoredTreeIsOneLine) {
  Tree t;
  t.files.put(kRoot + "/third_party/zlib/inflate.c", "int inflate(void) { return 0; }\n");
  t.files.put(kRoot + "/third_party/zlib/deflate.c", "int deflate(void) { return 0; }\n");
  t.files.put(kRoot + "/third_party/yaml/parse.c", "int yaml_parse(void) { return 0; }\n");
  t.files.put(kRoot + "/third_party/LICENCES", "words\n");
  t.files.put(kRoot + "/lib/vendor/huge.c", "struct Huge {\n  int x;\n};\n");
  const auto out = t.run({.path = ""});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "./: 13 files (c 9, text 2, binary 1, markdown 1), 14 symbols\n"
            "  app/           1 file: main\n"
            "    main.c       c, 1 symbol: main\n"
            "  lib/           5 files: Session, open_session, now_ms, dial\n"
            "    net/         3 files: Session, open_session, dial\n"
            "      dialer.c   c, 1 symbol: dial\n"
            "      session.c  c, 1 symbol: open_session\n"
            "      session.h  c, 3 symbols: Session, open_session\n"
            "    util/        1 file: now_ms\n"
            "      clock.h    c, 1 symbol: now_ms\n"
            "    vendor/      vendored, 1 file\n"
            "  third_party/   vendored, 4 files: yaml/, zlib/\n"
            "  README.md      markdown, 2 symbols\n"
            "  logo.png       binary\n"
            "  notes.txt      text\n");
}

// Asked for, a vendored tree is mapped like any other, and so is a directory inside it.
TEST(Map, AVendoredTreeIsMappedWhenAskedFor) {
  Tree t;
  t.files.put(kRoot + "/third_party/zlib/inflate.c", "int inflate(void) { return 0; }\n");
  t.files.put(kRoot + "/third_party/zlib/deflate.c", "int deflate(void) { return 0; }\n");
  t.files.put(kRoot + "/third_party/yaml/parse.c", "int yaml_parse(void) { return 0; }\n");
  auto out = t.run({.path = "third_party"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "third_party/: 3 files (c 3), 3 symbols\n"
            "  yaml/        1 file: yaml_parse\n"
            "    parse.c    c, 1 symbol: yaml_parse\n"
            "  zlib/        2 files: deflate, inflate\n"
            "    deflate.c  c, 1 symbol: deflate\n"
            "    inflate.c  c, 1 symbol: inflate\n");
  out = t.run({.path = "third_party/zlib"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "third_party/zlib/: 2 files (c 2), 2 symbols\n"
            "  deflate.c  c, 1 symbol: deflate\n"
            "  inflate.c  c, 1 symbol: inflate\n");
}

// More directories than a line should name are counted.
TEST(Map, AVendoredTreeNamesItsFirstDirectories) {
  Tree t;
  for (const char* name : {"a", "b", "c", "d", "e", "f", "g", "h"}) t.files.put(kRoot + "/vendor/" + name + "/x.c", "int x;\n");
  const auto out = t.run({.path = ""});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find("  vendor/        vendored, 8 files: a/, b/, c/, d/, e/, f/, and 2 more\n"), std::string::npos) << out.text;
}

}  // namespace
}  // namespace argus::query

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/find.h"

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
              "};\n"
              "int count();\n"
              "}  // namespace net\n");
    files.put(kRoot + "/net/session.cpp",
              "#include \"net/session.h\"\n"
              "namespace net {\n"
              "bool Session::open(const char* peer) {\n"
              "  return peer != nullptr;\n"
              "}\n"
              "int count() { return 1; }\n"
              "}  // namespace net\n");
    files.put(kRoot + "/util/open_file.cpp", "void open_file();\nvoid OpenAll();\n");
  }

  FindOutcome run(FindRequest request) {
    const auto report = indexer.refresh(kRoot, {});
    EXPECT_TRUE(report.ok) << report.error;
    return find(*store.snapshot(), request);
  }
};

// The definitions of a name, grouped by file, each with its span and signature, and its
// qualified name where the signature does not give it.
TEST(Find, FindsTheDefinitionsOfAName) {
  World w;
  const auto out = w.run({.name = "open"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.definitions, 2u);
  EXPECT_EQ(out.text,
            "2 definitions named open\n"
            "net/session.cpp\n"
            "  3-5  bool Session::open(const char* peer)  (net::Session::open)\n"
            "net/session.h\n"
            "  5    bool open(const char* peer)  (net::Session::open)\n");
  EXPECT_EQ(w.run({.name = "OPEN"}).definitions, 2u);  // case is ignored
}

// A scope narrows a name to the definitions whose qualified name ends with it.
TEST(Find, NarrowsByScope) {
  World w;
  EXPECT_EQ(w.run({.name = "Session::open"}).definitions, 2u);
  EXPECT_EQ(w.run({.name = "net::count"}).definitions, 2u);
  EXPECT_EQ(w.run({.name = "net::Session::Session"}).definitions, 1u);
  const auto none = w.run({.name = "Other::open"});
  ASSERT_TRUE(none.ok) << none.error;
  EXPECT_EQ(none.definitions, 0u);
  EXPECT_EQ(none.text, "no definition named Other::open\n");
}

// With no whole name to match, a name finds those that begin with it, and then those that hold
// its letters in order; a trailing * asks for the beginning outright.
TEST(Find, FallsBackToPrefixesThenCloseMatches) {
  World w;
  auto out = w.run({.name = "ope"});
  EXPECT_EQ(out.definitions, 4u);
  EXPECT_EQ(out.text.substr(0, out.text.find('\n')), "no definition named ope; 4 beginning with it");
  out = w.run({.name = "Open*"});
  EXPECT_EQ(out.definitions, 4u);
  EXPECT_EQ(out.text.substr(0, out.text.find('\n')), "4 definitions beginning with Open, 1 file");  // open_file.cpp
  out = w.run({.name = "opfl"});
  EXPECT_EQ(out.definitions, 1u);
  EXPECT_EQ(out.text,
            "no definition named or beginning with opfl; 1 close match\n"
            "util/open_file.cpp\n"
            "  1  void open_file()\n");
}

// Files are found by name as well, after the definitions.
TEST(Find, FindsFilesByName) {
  World w;
  const auto out = w.run({.name = "session"});
  EXPECT_EQ(out.files, 2u);
  EXPECT_EQ(out.definitions, 2u);  // the class and its constructor
  EXPECT_NE(out.text.find("2 definitions named session, 2 files\n"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("files\n  net/session.cpp\n  net/session.h\n"), std::string::npos) << out.text;
  EXPECT_EQ(w.run({.name = "open_file"}).files, 1u);
}

// Kind, language and path narrow what is found.
TEST(Find, Filters) {
  World w;
  EXPECT_EQ(w.run({.name = "open", .kinds = {core::SymbolKind::method}}).definitions, 2u);
  // No function is named open, so the functions beginning with it are given.
  const auto functions = w.run({.name = "open", .kinds = {core::SymbolKind::function}});
  EXPECT_EQ(functions.definitions, 2u);
  EXPECT_EQ(functions.text.substr(0, functions.text.find('\n')), "no definition named open; 2 beginning with it");
  EXPECT_EQ(w.run({.name = "open", .kinds = {core::SymbolKind::class_}}).definitions, 0u);
  EXPECT_EQ(w.run({.name = "open", .languages = {core::Language::python}}).definitions, 0u);
  EXPECT_EQ(w.run({.name = "open", .paths = {"net/session.h"}}).definitions, 1u);
  EXPECT_EQ(w.run({.name = "session", .paths = {"util"}}).files, 0u);
}

// An empty name is a question that cannot be answered.
TEST(Find, RefusesAnEmptyName) {
  World w;
  EXPECT_FALSE(w.run({.name = ""}).ok);
  EXPECT_FALSE(w.run({.name = "*"}).ok);
}

// The project's own definitions first, then those in its tests, then vendored ones, each in path
// order; files found by name the same.
TEST(Find, ListsOwnCodeBeforeTestsAndVendoredCode) {
  World w;
  w.files.put(kRoot + "/a_test.cpp", "void open();\n");
  w.files.put(kRoot + "/third_party/lib/open.cpp", "void open();\n");
  w.files.put(kRoot + "/zed/open.cpp", "void open();\n");
  w.files.put(kRoot + "/test/open.cpp", "int unrelated;\n");
  const auto out = w.run({.name = "open"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "5 definitions named open, 3 files\n"
            "net/session.cpp\n"
            "  3-5  bool Session::open(const char* peer)  (net::Session::open)\n"
            "net/session.h\n"
            "  5    bool open(const char* peer)  (net::Session::open)\n"
            "zed/open.cpp\n"
            "  1    void open()\n"
            "a_test.cpp\n"
            "  1    void open()\n"
            "third_party/lib/open.cpp\n"
            "  1    void open()\n"
            "files\n"
            "  zed/open.cpp\n"
            "  test/open.cpp\n"
            "  third_party/lib/open.cpp\n");
}

}  // namespace
}  // namespace argus::query

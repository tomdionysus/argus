//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/show.h"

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
              "}  // namespace net\n");
    files.put(kRoot + "/net/session.cpp",
              "#include \"net/session.h\"\n"
              "namespace net {\n"
              "// Opens the session to a peer.\n"
              "bool Session::open(const char* peer) {\n"
              "  return peer != nullptr;\n"
              "}\n"
              "int count() { return 1; }\n"
              "}  // namespace net\n");
  }

  ShowOutcome run(ShowRequest request) {
    const auto report = indexer.refresh(kRoot, {});
    EXPECT_TRUE(report.ok) << report.error;
    return show(files, kRoot, *store.snapshot(), request);
  }
};

// A name shows each definition's source with the comments above it, bodies before declarations.
TEST(Show, ShowsTheSourceOfADefinition) {
  World w;
  const auto out = w.run({.target = "Session::open"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.shown, 2u);
  EXPECT_EQ(out.text,
            "net/session.cpp:3-6  net::Session::open\n"
            "  3  // Opens the session to a peer.\n"
            "  4  bool Session::open(const char* peer) {\n"
            "  5    return peer != nullptr;\n"
            "  6  }\n"
            "net/session.h:5  net::Session::open\n"
            "  5    bool open(const char* peer);\n");
  EXPECT_EQ(w.run({.target = "open", .paths = {"net/session.h"}}).shown, 1u);
}

// A line span shows those lines, naming the definition that holds them.
TEST(Show, ShowsALineSpan) {
  World w;
  auto out = w.run({.target = "net/session.cpp:5"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "net/session.cpp:5  in net::Session::open\n"
            "  5    return peer != nullptr;\n");
  out = w.run({.target = "net/session.cpp:1-2"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "net/session.cpp:1-2\n"
            "  1  #include \"net/session.h\"\n"
            "  2  namespace net {\n");
  out = w.run({.target = "net/session.cpp:7-99"});  // cut at the file's end
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "net/session.cpp:7-8  in net\n"
            "  7  int count() { return 1; }\n"
            "  8  }  // namespace net\n");
}

// What cannot be shown is refused with the reason; a name with no definition is an empty answer.
TEST(Show, RefusesWhatItCannotShow) {
  World w;
  EXPECT_FALSE(w.run({.target = "net/session.cpp:40"}).ok);
  EXPECT_FALSE(w.run({.target = "net/session.cpp:5-3"}).ok);
  EXPECT_FALSE(w.run({.target = "net/missing.cpp:1"}).ok);
  EXPECT_FALSE(w.run({.target = ""}).ok);
  const auto none = w.run({.target = "close"});
  ASSERT_TRUE(none.ok) << none.error;
  EXPECT_EQ(none.shown, 0u);
  EXPECT_EQ(none.text, "no definition named close; find gives close matches\n");
}

// Over its budget the source is cut at a line and the rest counted.
TEST(Show, CutsAtTheBudget) {
  World w;
  std::string body = "void long_one() {\n";
  for (int i = 0; i < 200; ++i) body += "  call_something_with_a_long_name(" + std::to_string(i) + ");\n";
  body += "}\n";
  w.files.put(kRoot + "/long.cpp", body);
  const auto out = w.run({.target = "long_one", .budget = 100});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find("long.cpp:1-202  long_one\n    1  void long_one() {\n"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find(" more not shown; narrow with a line span (path:first-last) or raise budget\n"), std::string::npos) << out.text;
}

}  // namespace
}  // namespace argus::query

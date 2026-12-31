//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/brief.h"

#include <gtest/gtest.h>

#include "argus/index/indexer.h"
#include "argus/lang/parser.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::query {
namespace {

const std::string kRoot = "/w/r";

// A session with a declaration, a definition and a comment; a type deriving from it with its own
// `open`; callers by its type, a rival type and a free function of the name; and a test.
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
              "  // Opens the session to `peer`.\n"
              "  // False if it is already open.\n"
              "  bool open(const char* peer);\n"
              "  bool check();\n"
              "};\n"
              "}  // namespace net\n");
    files.put(kRoot + "/net/session.cpp",
              "#include \"net/session.h\"\n"
              "namespace net {\n"
              "bool Session::open(const char* peer) {\n"
              "  log(peer);\n"
              "  return check();\n"
              "}\n"
              "bool Session::check() { return true; }\n"
              "}  // namespace net\n");
    files.put(kRoot + "/net/tcp.h",
              "#include \"session.h\"\n"
              "namespace net {\n"
              "class Tcp : public Session {\n"
              " public:\n"
              "  bool open(const char* peer);\n"
              "  bool again() { return open(\"e\"); }\n"
              "};\n"
              "}  // namespace net\n");
    files.put(kRoot + "/net/dialer.cpp",
              "#include \"net/session.h\"\n"
              "namespace net {\n"
              "int connect(Session& session) {\n"
              "  session.open(\"a\");\n"
              "  return session.open(\"b\") ? session.open(\"c\") : 0;\n"
              "}\n"
              "void retry(Session* s) {\n"
              "  s->open(\"d\");\n"
              "  auto f = &Session::open;\n"
              "}\n"
              "}  // namespace net\n");
    files.put(kRoot + "/io/file.h",
              "namespace io {\n"
              "struct File {\n"
              "  bool open();\n"
              "};\n"
              "bool open(const char* path);\n"
              "}  // namespace io\n");
    files.put(kRoot + "/io/copy.cpp",
              "#include \"io/file.h\"\n"
              "#include \"net/session.h\"\n"
              "namespace io {\n"
              "bool copy(File& from, net::Session* to) {\n"
              "  auto other = make();\n"
              "  from.open();\n"
              "  to->open(\"x\");\n"
              "  other.open();\n"
              "  return io::open(\"p\");\n"
              "}\n"
              "}  // namespace io\n");
    files.put(kRoot + "/test/session_test.cpp",
              "#include \"net/session.h\"\n"
              "TEST(Session, OpensOnce) {\n"
              "  net::Session session(3);\n"
              "  EXPECT_TRUE(session.open(\"peer\"));\n"
              "}\n");
  }

  BriefOutcome run(BriefRequest request) {
    const auto report = indexer.refresh(kRoot, {});
    EXPECT_TRUE(report.ok) << report.error;
    return brief(files, kRoot, *store.snapshot(), request);
  }
};

// The design's example: where the definition is, its signature and comment, the calls resolved
// to it outside the tests by file and enclosing definition, what it calls, what overrides it,
// and the tests that call it. The calls matched by name and those left out are counted only.
TEST(Brief, BriefsAMethod) {
  World w;
  const auto out = w.run({.name = "Session::open"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.definitions, 1u);
  EXPECT_EQ(out.text,
            "net::Session::open  method  net/session.cpp:3-6, net/session.h:7\n"
            "  bool open(const char* peer)\n"
            "  // Opens the session to `peer`.\n"
            "  // False if it is already open.\n"
            "callers outside the tests: 5 calls; 1 more matched by name only; 3 calls to other `open`s left out\n"
            "  io/copy.cpp  copy 7\n"
            "  net/dialer.cpp  connect 4, 5; retry 8\n"
            "calls:\n"
            "  log    not defined in the index\n"
            "  check  net/session.cpp:7  net::Session::check\n"
            "overridden in:\n"
            "  net/tcp.h:5  net::Tcp::open\n"
            "tests: 1 call\n"
            "  test/session_test.cpp  TEST(Session, OpensOnce) 4\n");
}

// A method that hides a base's says which; the calls through the base are counted, not listed,
// in the callers and in the tests alike. A call is labelled with the definition holding it, its
// own first line included.
TEST(Brief, SaysWhatAMethodOverrides) {
  World w;
  const auto out = w.run({.name = "Tcp::open"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "net::Tcp::open  method  net/tcp.h:5\n"
            "  bool open(const char* peer)\n"
            "callers outside the tests: 1 call; 5 more through a base; 1 more matched by name only; 2 calls to other `open`s left out\n"
            "  net/tcp.h  Tcp::again 6\n"
            "overrides:\n"
            "  net/session.cpp:3  net::Session::open\n"
            "tests: no calls; 1 through a base\n");
}

// A C++ method overrides only a C++ one: a TypeScript class of the same name as its base is
// another program's (Forest Quest, 0.1.6: Groundkeeper::tend listed common/Keeper.ts).
TEST(Brief, AnOverrideIsInTheMethodsOwnLanguage) {
  World w;
  w.files.put(kRoot + "/web/session.ts", "export class Session {\n  open(peer: string): boolean { return true }\n}\n");
  const auto out = w.run({.name = "Tcp::open"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find("overrides:\n  net/session.cpp:3  net::Session::open\n"), std::string::npos) << out.text;
  EXPECT_EQ(out.text.find("web/session.ts"), std::string::npos) << out.text;
}

// A TypeScript module's declaration that is not exported is its file's own: the path chooses the
// exported one, whose uses are its own file's and its importers', and the others' uses are not
// its (Nightcap 63: three `Standing`s headlined as one).
TEST(Brief, AModulesOwnDeclarationIsItsFilesAlone) {
  World w;
  w.files.put(kRoot + "/common/types.ts", "export interface Standing { x: number }\nexport interface Car extends Standing { y: number }\n");
  w.files.put(kRoot + "/src/streets.ts", "import type { Standing } from '../common/types'\nexport function place(s: Standing): number { return s.x }\n");
  w.files.put(
      kRoot + "/src/build.ts",
      "import type { Car } from '../common/types'\ninterface Standing { at: number }\nexport function cost(s: Standing, c: Car): number { return s.at }\n");
  w.files.put(kRoot + "/tools/preview.ts", "interface Standing { z: number }\nexport const see = (s: Standing) => s.z\n");
  const auto out = w.run({.name = "Standing", .paths = {"common/types.ts"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.substr(0, out.text.find('\n')), "Standing  interface  common/types.ts:1") << out.text;
  EXPECT_NE(out.text.find("src/streets.ts"), std::string::npos) << out.text;
  EXPECT_EQ(out.text.find("src/build.ts"), std::string::npos) << out.text;
  EXPECT_EQ(out.text.find("tools/preview.ts"), std::string::npos) << out.text;
  const auto all = w.run({.name = "Standing"});
  ASSERT_TRUE(all.ok) << all.error;
  EXPECT_EQ(all.definitions, 3u) << all.text;
}

// A class exported by a later statement is the one its importers use: the brief chosen by its path
// credits their uses and lists its tests, and leaves nothing out as another's (Tenkai's Scene:
// "2 references; 125 references to other `Scene`s left out", "tests: none", with 21 importers).
TEST(Brief, AClassExportedByALaterStatementIsCreditedItsImportersUses) {
  World w;
  w.files.put(kRoot + "/lib/Scene.ts", "export interface SceneOptions { a: number }\nclass Scene {\n  constructor() {}\n}\n\nexport default Scene\n");
  w.files.put(kRoot + "/game/Scene.ts", "export class Scene {\n  run() {}\n}\n");
  w.files.put(kRoot + "/src/stage.ts", "import Scene from '../lib/Scene.ts'\nexport function stage() {\n  return new Scene()\n}\n");
  w.files.put(kRoot + "/spec/Scene_spec.ts", "import Scene from '../lib/Scene.ts'\ndescribe('Scene', () => {\n  var x1 = new Scene()\n})\n");
  const auto out = w.run({.name = "Scene", .paths = {"lib/Scene.ts"}});
  ASSERT_TRUE(out.ok) << out.error;
  // Two modules' exported classes of one name are still one candidate here, and the head names both.
  EXPECT_NE(out.text.substr(0, out.text.find('\n')).find("lib/Scene.ts:2-4"), std::string::npos) << out.text;
  EXPECT_EQ(out.text.find("left out"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("src/stage.ts"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("spec/Scene_spec.ts"), std::string::npos) << out.text;
  EXPECT_EQ(out.text.find("tests: none"), std::string::npos) << out.text;
}

// A path given with the name leads the head with the definition under it, and the head's kind is
// that definition's: a page of the documents headed with the same name does not stand before it
// (Tenkai's Scene, headed "heading  docs/api/Scene.md" with lib/Scene.ts past the cut).
TEST(Brief, ThePathGivenLeadsTheHead) {
  World w;
  w.files.put(kRoot + "/docs/api/Scene.md", "# Scene\n\nA layer of a game.\n");
  w.files.put(kRoot + "/game/Scene.ts", "export class Scene {\n  run() {}\n}\n");
  w.files.put(kRoot + "/lib/Scene.ts", "export interface SceneOptions { a: number }\nclass Scene {\n  constructor() {}\n}\n\nexport default Scene\n");
  const auto out = w.run({.name = "Scene", .paths = {"lib/Scene.ts"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.substr(0, out.text.find('\n')), "Scene  class  lib/Scene.ts:2-4, docs/api/Scene.md:1-3, game/Scene.ts:1-3") << out.text;
  EXPECT_NE(out.text.find("\n  class Scene\n"), std::string::npos) << out.text;
}

// Overloads share one qualified name and the text does not tell their calls apart, so the head
// says they are merged.
TEST(Brief, MergedOverloadsAreSaid) {
  World w;
  w.files.put(kRoot + "/t/split.h", "namespace t {\nvoid split(int text, bool keep);\nint split(int text);\n}\n");
  w.files.put(kRoot + "/t/use.cpp", "#include \"t/split.h\"\nvoid u() { t::split(1, true); t::split(2); }\n");
  const auto out = w.run({.name = "t::split"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.substr(0, out.text.find('\n')), "t::split  function  t/split.h:2, t/split.h:3  (2 overloads, not told apart)") << out.text;
}

// Under merged overloads the calls are each overload's own, apart, and a call of the merged name
// names no one overload as its target: the text does not say which it is (Tir ML, on 0.1.8:
// `split_words` shown calling search.cpp:110, the one overload it could never be).
TEST(Brief, MergedOverloadsKeepTheirCallsApart) {
  World w;
  w.files.put(kRoot + "/t/util.h", "namespace t {\nvoid each(int n);\nvoid classify(int n);\n}\n");
  w.files.put(kRoot + "/t/search.cpp", "#include \"t/util.h\"\nnamespace t {\nvoid split(int n, void (*f)(int)) { each(n); }\n}\n");
  w.files.put(kRoot + "/t/splitter.cpp",
              "#include \"t/util.h\"\nnamespace t {\nvoid split(int n, bool keep) { classify(n); }\nint split(int n) { split(n, true); return 0; }\n}\n");
  const auto out = w.run({.name = "t::split"});
  ASSERT_TRUE(out.ok) << out.error;
  const std::size_t from = out.text.find("\ncalls");
  ASSERT_NE(from, std::string::npos) << out.text;
  const std::string calls = out.text.substr(from + 1);
  EXPECT_EQ(calls.substr(0, calls.find("tests:")),
            "calls, in t/search.cpp:3:\n"
            "  each  t/util.h:2  t::each\n"
            "calls, in t/splitter.cpp:3:\n"
            "  classify  t/util.h:3  t::classify\n"
            "calls, in t/splitter.cpp:4:\n"
            "  split  one of 3 overloads: t/splitter.cpp:3, t/splitter.cpp:4, and 1 more  t::split\n")
      << out.text;
}

// Brief folds the names the index does not define to one line under "calls:", as refs does.
TEST(Brief, CalleesNotInTheIndexAreFoldedToOneLine) {
  World w;
  w.files.put(kRoot + "/net/fold.cpp", "void tick() {}\nvoid spin() {\n  push(1);\n  tick();\n  pop();\n}\n");
  const auto out = w.run({.name = "spin"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find("calls:\n  tick  net/fold.cpp:1  tick\n  not defined in the index: push, pop\n"), std::string::npos) << out.text;
}

// Each overload is named once, at its definition ahead of its declaration, so "and n more" counts
// overloads, not places (Tir ML: "one of 3 overloads: ..., and 4 more").
TEST(Brief, EachOverloadIsNamedOnceByItsDefinition) {
  World w;
  w.files.put(kRoot + "/t/f.h", "namespace t {\nint f(int a);\nint f(double b);\nint f(int a, int b);\n}\n");
  w.files.put(kRoot + "/t/f.cpp",
              "#include \"t/f.h\"\nnamespace t {\nint f(int a) { return a; }\nint f(double b) { return 1; }\nint f(int a, int b) { return a + b; }\n}\n");
  w.files.put(kRoot + "/t/g.cpp", "#include \"t/f.h\"\nnamespace t {\nint g() { return f(1); }\n}\n");
  const auto out = w.run({.name = "t::g"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find("  f  one of 3 overloads: t/f.cpp:3, t/f.cpp:4, and 1 more  t::f\n"), std::string::npos) << out.text;
}

// A type and its constructors are one definition. Every reference is counted, the tests apart,
// and the types naming it as a base are listed.
TEST(Brief, BriefsATypeWithItsConstructors) {
  World w;
  const auto out = w.run({.name = "Session"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.definitions, 1u);
  EXPECT_EQ(out.text,
            "net::Session  class  net/session.h:2-9\n"
            "  class Session\n"
            "used outside the tests: 7 references\n"
            "  io/copy.cpp  copy 4\n"
            "  net/dialer.cpp  connect 3; retry 7, 9\n"
            "  net/session.cpp  Session::open 3; Session::check 7\n"
            "  net/tcp.h  Tcp 3\n"
            "implemented by:\n"
            "  net/tcp.h:3  net::Tcp\n"
            "tests: 2 references\n"
            "  test/session_test.cpp  TEST(Session, OpensOnce) 2, 3\n");
}

// A name that gives several definitions is not briefed: they are listed, to be chosen by scope or
// path. A path that leaves one briefs it.
TEST(Brief, ListsTheDefinitionsOfASharedName) {
  World w;
  auto out = w.run({.name = "open"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.definitions, 4u);
  EXPECT_EQ(out.text,
            "open names 4 definitions; brief one by its scope or a path\n"
            "  io/file.h:3          method    io::File::open\n"
            "  io/file.h:5          function  io::open\n"
            "  net/session.cpp:3-6  method    net::Session::open\n"
            "  net/tcp.h:5          method    net::Tcp::open\n");
  out = w.run({.name = "open", .paths = {"net/tcp.h"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.definitions, 1u);
  EXPECT_EQ(out.text.find("net::Tcp::open  method  net/tcp.h:5\n"), 0u) << out.text;
  out = w.run({.name = "open", .budget = 50});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find(" more not shown; narrow with a scope or a path or raise budget\n"), std::string::npos) << out.text;
}

// Nothing calls it, and no test does: said, since it is what a change turns on. A free function
// has no overrides to name.
TEST(Brief, SaysThatNothingCallsIt) {
  World w;
  const auto out = w.run({.name = "retry"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "net::retry  function  net/dialer.cpp:7-10\n"
            "  void retry(Session* s)\n"
            "callers: none\n"
            "calls:\n"
            "  open  net/session.cpp:3  net::Session::open\n"
            "tests: none\n");
}

// A name with no definition succeeds and says so; no name at all is a question that cannot be
// asked.
TEST(Brief, SaysWhenNothingIsNamed) {
  World w;
  auto out = w.run({.name = "nothing"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.definitions, 0u);
  EXPECT_EQ(out.text, "no definition named nothing\n");
  out = w.run({.name = "Other::open"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no definition named Other::open\n");
  out = w.run({.name = "Session::close"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.rfind("no definition named Session::close; net::Session  (net/session.h:", 0), 0u) << out.text;
  out = w.run({.name = ""});
  EXPECT_FALSE(out.ok);
  EXPECT_EQ(out.error, "brief needs a name");
}

// The comment is given as written, four lines of it, and never the body.
TEST(Brief, CutsALongComment) {
  World w;
  w.files.put(kRoot + "/net/long.h",
              "// One.\n"
              "// Two.\n"
              "// Three.\n"
              "// Four.\n"
              "// Five.\n"
              "// Six.\n"
              "int tally(int a) {\n"
              "  return a + 1;\n"
              "}\n");
  const auto out = w.run({.name = "tally"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "tally  function  net/long.h:7-9\n"
            "  int tally(int a)\n"
            "  // One.\n"
            "  // Two.\n"
            "  // Three.\n"
            "  // Four.\n"
            "  ...\n"
            "callers: none\n"
            "tests: none\n");
}

// When the tests use it, the head of the callers says they are left out of its count, so that it
// is not read against refs' count, which has them (Forest Quest; Macha at 0.1.6).
TEST(Brief, TheCallersSayTheyLeaveTheTestsOut) {
  World w;
  auto out = w.run({.name = "Session::open"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find("\ncallers outside the tests: 5 calls;"), std::string::npos) << out.text;
  w.files.put(kRoot + "/test/session_test.cpp", "int nothing();\n");
  out = w.run({.name = "Session::open"});
  EXPECT_NE(out.text.find("\ncallers: 5 calls;"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("\ntests: none"), std::string::npos) << out.text;
}

// A definition with hundreds of callers still shows its tests: each section has its share of
// the budget, the callers say how many they left out, and the whole stays within the budget.
TEST(Brief, GivesEachSectionItsShare) {
  World w;
  for (int i = 0; i < 200; ++i) {
    const std::string n = std::to_string(1000 + i).substr(1);
    w.files.put(kRoot + "/gen/c" + n + ".cpp", "#include \"net/session.h\"\nvoid f" + n + "(net::Session& s) {\n  s.open(\"x\");\n}\n");
  }
  const auto out = w.run({.name = "Session::open", .budget = 200});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_LE(out.text.size(), 800u) << out.text;
  const std::string heading = "callers outside the tests: 205 calls; 1 more matched by name only; 3 calls to other `open`s left out\n";
  const auto callers = out.text.find(heading);
  ASSERT_NE(callers, std::string::npos) << out.text;
  const auto note = out.text.find("  ... ", callers);
  ASSERT_NE(note, std::string::npos) << out.text;
  std::size_t shown = 0;
  for (std::size_t at = callers + heading.size(); at < note; at = out.text.find('\n', at) + 1) {
    EXPECT_EQ(out.text.compare(at, 7, "  gen/c"), 0) << out.text;
    ++shown;
  }
  EXPECT_GT(shown, 0u);
  EXPECT_EQ(out.text.substr(note, out.text.find('\n', note) - note),
            "  ... " + std::to_string(205 - shown) + " more not shown; refs lists them all, or raise budget");
  EXPECT_NE(out.text.find("overridden in:\n  net/tcp.h:5  net::Tcp::open\n"), std::string::npos) << out.text;
  EXPECT_TRUE(out.text.ends_with("tests: 1 call\n  test/session_test.cpp  TEST(Session, OpensOnce) 4\n")) << out.text;
}

// A section with no room for a row says so without counting again: its heading has the count.
TEST(Brief, SaysWhenASectionShowsNothing) {
  World w;
  for (int i = 0; i < 200; ++i) {
    const std::string n = std::to_string(1000 + i).substr(1);
    w.files.put(kRoot + "/gen/c" + n + ".cpp", "#include \"net/session.h\"\nvoid f" + n + "(net::Session& s) {\n  s.open(\"x\");\n}\n");
  }
  const auto out = w.run({.name = "Session::open", .budget = 50});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find("callers outside the tests: 205 calls; 1 more matched by name only; 3 calls to other `open`s left out\n"
                          "  ... not shown; refs lists them all, or raise budget\n"),
            std::string::npos)
      << out.text;
  EXPECT_EQ(out.text.find(" more not shown"), std::string::npos) << out.text;
}

}  // namespace
}  // namespace argus::query

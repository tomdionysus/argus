//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/refs.h"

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
    files.put(kRoot + "/test/session_test.cpp",
              "#include \"net/session.h\"\n"
              "TEST(Session, OpensOnce) {\n"
              "  net::Session session(3);\n"
              "  EXPECT_TRUE(session.open(\"peer\"));\n"
              "}\n");
  }

  RefsOutcome run(RefsRequest request) {
    const auto report = indexer.refresh(kRoot, {});
    EXPECT_TRUE(report.ok) << report.error;
    return refs(files, kRoot, *store.snapshot(), request);
  }
};

// The design's example: callers grouped by file, each labelled with the definition it is in, the
// heading saying where the definition they resolve to is. Every receiver here is a Session.
TEST(Refs, ListsCallersByName) {
  World w;
  const auto out = w.run({.target = "Session::open", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 5u);
  EXPECT_EQ(out.text,
            "5 calls to net::Session::open  (net/session.h:5)\n"
            "net/dialer.cpp\n"
            "  4  connect  session.open(\"a\");\n"
            "  5  connect  return session.open(\"b\") ? session.open(\"c\") : 0;  (2 calls)\n"
            "  8  retry    s->open(\"d\");\n"
            "test/session_test.cpp\n"
            "  4  TEST(Session, OpensOnce)  EXPECT_TRUE(session.open(\"peer\"));\n");
}

// What a definition calls: each name, the lines it is called on, and the definition the calls
// resolve to, which another definition of the name does not change.
TEST(Refs, ListsCallees) {
  World w;
  auto out = w.run({.target = "connect", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 1u);
  EXPECT_EQ(out.text,
            "1 name called by net::connect  (net/dialer.cpp:3-6)\n"
            "  open  4, 5  net/session.h:5  net::Session::open\n");
  out = w.run({.target = "OpensOnce", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "2 names called by TEST(Session, OpensOnce)  (test/session_test.cpp:2-5)\n"
            "  EXPECT_TRUE  4  not defined in the index\n"
            "  open         4  net/session.h:5  net::Session::open\n");
  w.files.put(kRoot + "/io/file.h", "struct File {\n  bool open();\n};\n");
  out = w.run({.target = "connect", .kind = RefsKind::callees});
  EXPECT_EQ(out.text,
            "1 name called by net::connect  (net/dialer.cpp:3-6)\n"
            "  open  4, 5  net/session.h:5  net::Session::open\n");
  out = w.run({.target = "nothing", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no definition named nothing\n");
}

// A call through a base the index does not define is no one override's, least of all a test
// fixture's: the callee says it goes through a base and names the overrides (49, Dagda's
// `_context.readiness()` on a `dannan::Context&`).
TEST(Refs, ACalleeThroughAnUnindexedBaseIsMarked) {
  World w;
  w.files.put(kRoot + "/net/checked.h", "class Checked final : public ext::Context {\n public:\n  int readiness() override;\n};\n");
  w.files.put(kRoot + "/node.cpp", "class Node {\n  ext::Context& _context;\n  int health() { return _context.readiness(); }\n};\n");
  const auto out = w.run({.target = "health", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 name called by Node::health  (node.cpp:3)\n"
            "  readiness  3  through a base: net/checked.h:3  Checked::readiness\n");
}

// A line holding more than one use says how many, so that the heading's count adds up from the
// lines shown (tomcully.com: "3 more matched by name only" over two lines).
TEST(Refs, ALineHoldingSeveralUsesSaysHowMany) {
  World w;
  w.files.put(kRoot + "/net/pair.cpp", "int both(Thing& t, Other& o) { return t.open(1) + o.open(2); }\n");
  const auto out = w.run({.target = "open", .kind = RefsKind::callers, .paths = {"net/pair.cpp"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 2u);
  EXPECT_EQ(out.text,
            "no calls to net::Session::open  (net/session.h:5); 2 matched by name only\n"
            "net/pair.cpp\n"
            "  1  int both(Thing& t, Other& o) { return t.open(1) + o.open(2); }  (2 calls)\n");
}

// A name matches definitions in its own language family only (the LDC's ruling on (c)): a
// script's `get().open()` is no call of a C++ method, however the names agree (Forest Quest 59:
// TS and canvas `context.restore()` drawn into Felled::restore).
TEST(Refs, MatchesComeFromTheSameLanguageOnly) {
  World w;
  w.files.put(kRoot + "/web/view.ts", "export function show() {\n  get().open();\n}\n");
  w.files.put(kRoot + "/net/pool.cpp", "#include \"net/session.h\"\nvoid warm() { make().open(\"x\"); }\n");
  const auto out = w.run({.target = "Session::open", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.find("web/view.ts"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("net/pool.cpp"), std::string::npos) << "a C++ call by name still counts: " << out.text;
}

// A definition only the tests hold is never reached from the project's own code (the LDC's
// ruling on (c)): production code does not call into its tests, however the names agree.
TEST(Refs, ProductionCodeNeverReachesIntoTheTests) {
  World w;
  w.files.put(kRoot + "/test/rig.h", "struct Rig {\n  void settle();\n};\n");
  w.files.put(kRoot + "/net/loop.cpp", "void spin() { make().settle(); }\n");
  w.files.put(kRoot + "/test/loop_test.cpp", "void check() { make().settle(); }\n");
  const auto out = w.run({.target = "Rig::settle", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.find("net/loop.cpp"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("test/loop_test.cpp"), std::string::npos) << "a test's call by name still counts: " << out.text;
}

// A call matched by name only is a call of something that can be called (the LDC's ruling on
// (c)): never a field declared as a number, a string or a container, nor a namespace or an enum;
// a field whose type might hold a function still matches, as it may be called so.
TEST(Refs, ACallByNameMatchesOnlyWhatCanBeCalled) {
  World w;
  w.files.put(kRoot + "/net/range.h", "struct Range {\n  std::size_t size;\n  Handler done;\n};\n");
  w.files.put(kRoot + "/net/use.cpp", "int f() { return make().size() + make().done(); }\n");
  const auto size = w.run({.target = "Range::size", .kind = RefsKind::callers});
  ASSERT_TRUE(size.ok) << size.error;
  EXPECT_EQ(size.text.find("net/use.cpp"), std::string::npos) << size.text;
  const auto done = w.run({.target = "Range::done", .kind = RefsKind::callers});
  ASSERT_TRUE(done.ok) << done.error;
  EXPECT_NE(done.text.find("net/use.cpp"), std::string::npos) << "a field of a type that may be callable still matches: " << done.text;
}

// The calls of names the index does not define (the standard library's, mostly) are folded to one
// closing line, so the project's own callees are not lost among them; one alone keeps its row.
TEST(Refs, CalleesNotInTheIndexAreFoldedToOneLine) {
  World w;
  w.files.put(kRoot + "/net/fold.cpp", "void tick() {}\nvoid spin() {\n  push(1);\n  tick();\n  pop();\n  push(2);\n}\n");
  const auto out = w.run({.target = "spin", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_NE(out.text.find("\n  not defined in the index: push 3, 6; pop 5\n"), std::string::npos) << out.text;
  EXPECT_EQ(out.text.find("  push  "), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("  tick  4  "), std::string::npos) << out.text;
  EXPECT_TRUE(out.text.ends_with("  not defined in the index: push 3, 6; pop 5\n")) << out.text;
}

// Every reference, calls or not, narrowed by path; an edit is seen, its old copy not.
TEST(Refs, ListsEveryReference) {
  World w;
  auto out = w.run({.target = "open", .paths = {"net"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "5 references to net::Session::open  (net/session.h:5)\n"
            "net/dialer.cpp\n"
            "  4  connect  session.open(\"a\");\n"
            "  5  connect  return session.open(\"b\") ? session.open(\"c\") : 0;  (2 references)\n"
            "  8  retry    s->open(\"d\");\n"
            "  9  retry    auto f = &Session::open;\n");
  w.files.put(kRoot + "/net/dialer.cpp", "void retry(Session* s) {\n  s->open(\"d\");\n}\n");
  out = w.run({.target = "open", .paths = {"net"}});
  EXPECT_EQ(out.text,
            "1 reference to net::Session::open  (net/session.h:5)\n"
            "net/dialer.cpp\n"
            "  2  retry  s->open(\"d\");\n");
}

// Nothing found is an empty answer; a scope no definition has is said, the hits still by name.
TEST(Refs, SaysWhatItCouldNotMatch) {
  World w;
  auto out = w.run({.target = "nothing"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 0u);
  EXPECT_EQ(out.text, "no references to nothing\n");
  out = w.run({.target = "nothing", .paths = {"nowhere"}});
  EXPECT_EQ(out.text, "no references to nothing; no file matches nowhere\n");
  out = w.run({.target = "Other::open", .kind = RefsKind::callers, .paths = {"test"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to open, matched by name; no definition named Other::open\n"
            "test/session_test.cpp\n"
            "  4  TEST(Session, OpensOnce)  EXPECT_TRUE(session.open(\"peer\"));\n");
  EXPECT_FALSE(w.run({.target = ""}).ok);
}

// A scoped target's heading names its definition, the receiver's type having decided; a name
// without a scope that several definitions share is said to be so.
TEST(Refs, SaysWhenTheNameIsShared) {
  World w;
  w.files.put(kRoot + "/io/file.h", "struct File {\n  bool open();\n};\n");
  auto out = w.run({.target = "Session::open", .kind = RefsKind::callers, .paths = {"test"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to net::Session::open  (net/session.h:5)\n"
            "test/session_test.cpp\n"
            "  4  TEST(Session, OpensOnce)  EXPECT_TRUE(session.open(\"peer\"));\n");
  out = w.run({.target = "open", .kind = RefsKind::callers, .paths = {"test"}});
  EXPECT_EQ(out.text,
            "1 call to open, which names 2 definitions\n"
            "to net::Session::open  (net/session.h:5):\n"
            "test/session_test.cpp\n"
            "  4  TEST(Session, OpensOnce)  EXPECT_TRUE(session.open(\"peer\"));\n");
}

// A scoped name whose scope the index defines, without that member, is a miss: it is answered as
// find answers it, naming the scope's members, not with the bare name's uses (33). A scope
// outside the index (`std::sort`) still has its name's uses matched by name.
TEST(Refs, AScopedMissNamesTheScopesMembers) {
  World w;
  auto out = w.run({.target = "Session::close", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 0u);
  EXPECT_EQ(out.text, "no definition named Session::close; net::Session  (net/session.h:2) has 2 members: Session, open\n");
  out = w.run({.target = "Session::close", .kind = RefsKind::uses});
  EXPECT_EQ(out.text, "no definition named Session::close; net::Session  (net/session.h:2) has 2 members: Session, open\n");
  out = w.run({.target = "Session::close", .kind = RefsKind::callees});
  EXPECT_EQ(out.text, "no definition named Session::close; net::Session  (net/session.h:2) has 2 members: Session, open\n");
  out = w.run({.target = "ext::Pipe::open", .kind = RefsKind::callers, .paths = {"net"}});
  EXPECT_EQ(out.hits, 4u) << out.text;
}

TEST(Refs, CutsAtTheBudget) {
  World w;
  std::string many = "void run(Session& s) {\n";
  for (int i = 0; i < 200; ++i) many += "  s.open(\"" + std::to_string(i) + "\");\n";
  many += "}\n";
  w.files.put(kRoot + "/net/many.cpp", many);
  const auto out = w.run({.target = "open", .budget = 100});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 206u);
  // The one call in the test is among those cut, and the note says so.
  EXPECT_NE(out.text.find("... 194 more not shown (1 in tests); narrow with a path or raise budget"), std::string::npos) << out.text;
  EXPECT_LT(out.text.size(), 600u);
}

// Files that use and extend the World's Session, in C++ and in TypeScript.
void add_extensions(World& w) {
  w.files.put(kRoot + "/net/tcp.h",
              "#include \"session.h\"\n"
              "namespace net {\n"
              "class Tcp : public Session {};\n"
              "struct Udp final : net::Session, Other {};\n"
              "class Far : public other::Session {};\n"
              "}  // namespace net\n");
  w.files.put(kRoot + "/web/socket.ts",
              "import { Session } from \"../net/session\";\n"
              "export class Socket extends Base implements Session {}\n");
}

// The types naming a name as a base or an interface, by file, each with its signature. A scoped
// target keeps what is written without a scope and drops what is written under another.
TEST(Refs, ListsImplementations) {
  World w;
  add_extensions(w);
  auto out = w.run({.target = "Session", .kind = RefsKind::implementations});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 4u);
  EXPECT_EQ(out.text,
            "4 implementations of Session, matched by name; it names 2 definitions\n"
            "net/tcp.h\n"
            "  3  net::Tcp  class Tcp : public Session\n"
            "  4  net::Udp  struct Udp final : net::Session, Other\n"
            "  5  net::Far  class Far : public other::Session\n"
            "web/socket.ts\n"
            "  2  Socket  export class Socket extends Base implements Session\n");
  out = w.run({.target = "net::Session", .kind = RefsKind::implementations, .paths = {"net"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "2 implementations of net::Session, matched by name  (net/session.h:2); 1 other definition has the name\n"
            "net/tcp.h\n"
            "  3  net::Tcp  class Tcp : public Session\n"
            "  4  net::Udp  struct Udp final : net::Session, Other\n");
  out = w.run({.target = "Tcp", .kind = RefsKind::implementations});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no implementations of Tcp\n");
}

// The files whose includes or imports resolve to a path, one line for each, the target as
// written. An import of a script does not name a header of the same stem.
TEST(Refs, ListsWhatIncludesAFile) {
  World w;
  add_extensions(w);
  auto out = w.run({.target = "net/session.h", .kind = RefsKind::includes});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 3u);
  EXPECT_EQ(out.text,
            "3 files include or import net/session.h, resolved by path\n"
            "net/dialer.cpp:1         net/session.h\n"
            "net/tcp.h:1              session.h\n"
            "test/session_test.cpp:1  net/session.h\n");
  out = w.run({.target = "net/session.h", .kind = RefsKind::includes, .paths = {"test"}});
  EXPECT_EQ(out.text,
            "1 file includes or imports net/session.h, resolved by path\n"
            "test/session_test.cpp:1  net/session.h\n");
  out = w.run({.target = "net/tcp.h", .kind = RefsKind::includes});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no file includes or imports net/tcp.h\n");
  out = w.run({.target = "net/none.h", .kind = RefsKind::includes});
  EXPECT_EQ(out.text, "no file includes or imports net/none.h; it is not in the index\n");
}

// A path the index does not hold resolves nothing: `#include <time.h>` is the system's header,
// not a missing `sched/time.h` (71, Dannan). An include written as exactly that path is listed,
// as written and not as resolved, so `refs includes vector` still answers.
TEST(Refs, NothingResolvesToAPathNotInTheIndex) {
  World w;
  w.files.put(kRoot + "/sched/pacing.cpp", "#include <time.h>\n#include <vector>\nint pace();\n");
  auto out = w.run({.target = "sched/time.h", .kind = RefsKind::includes});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 0u) << out.text;
  EXPECT_EQ(out.text, "no file includes or imports sched/time.h; it is not in the index\n");
  out = w.run({.target = "vector", .kind = RefsKind::includes});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 file includes or imports vector as written; it is not in the index\n"
            "sched/pacing.cpp:2  vector\n");
}

// Each language looks for what it includes or imports its own way: beside the file, then from the
// directories above it. What a build or a package manager would add is not guessed at.
TEST(Refs, ResolvesIncludesByPath) {
  using core::Language;
  using core::RelationKind;
  struct Case {
    Language language;
    const char* from;
    RelationKind kind;
    const char* target;
    const char* path;
    bool resolves;
  };
  const Case cases[] = {
      {Language::cpp, "net/pool.cpp", RelationKind::include, "session.h", "net/session.h", true},
      {Language::cpp, "net/pool.cpp", RelationKind::include, "net/session.h", "net/session.h", true},
      {Language::cpp, "src/a.cpp", RelationKind::include, "../include/x.h", "include/x.h", true},
      {Language::cpp, "a.cpp", RelationKind::include, "session.h", "lib/net/session.h", true},
      {Language::c, "a.c", RelationKind::include, "ession.h", "net/session.h", false},
      {Language::cpp, "a.cpp", RelationKind::include, "vector", "vector.h", false},
      {Language::typescript, "web/a.ts", RelationKind::import, "./b", "web/b.ts", true},
      {Language::typescript, "web/a.ts", RelationKind::import, "./b.js", "web/b.ts", true},
      {Language::javascript, "web/a.js", RelationKind::import, "../lib", "lib/index.js", true},
      {Language::tsx, "web/a.tsx", RelationKind::import, "./types", "web/types.d.ts", true},
      {Language::typescript, "web/a.ts", RelationKind::import, "react", "node_modules/react/index.js", false},
      {Language::typescript, "web/a.ts", RelationKind::import, "./b", "web/b.h", false},
      {Language::typescript, "web/a.ts", RelationKind::import, "./b", "web/bc.ts", false},
      {Language::python, "pkg/a.py", RelationKind::import, "pkg.b", "pkg/b.py", true},
      {Language::python, "x.py", RelationKind::import, "pkg", "src/pkg/__init__.py", true},
      {Language::python, "pkg/sub/a.py", RelationKind::import, ".b", "pkg/sub/b.py", true},
      {Language::python, "pkg/sub/a.py", RelationKind::import, "..c", "pkg/c.py", true},
      {Language::python, "pkg/sub/a.py", RelationKind::import, "..", "pkg/__init__.py", true},
      {Language::python, "pkg/sub/a.py", RelationKind::import, ".b", "b.py", false},
      {Language::python, "pkg/a.py", RelationKind::import, "os", "pkg/os_util.py", false},
      {Language::rust, "src/lib.rs", RelationKind::include, "net", "src/net.rs", true},
      {Language::rust, "src/lib.rs", RelationKind::include, "net", "src/net/mod.rs", true},
      {Language::rust, "src/net.rs", RelationKind::include, "tcp", "src/net/tcp.rs", true},
      {Language::rust, "src/net/mod.rs", RelationKind::include, "tcp", "src/net/tcp.rs", true},
      {Language::rust, "src/net.rs", RelationKind::include, "tcp", "src/tcp.rs", false},
      {Language::rust, "src/main.rs", RelationKind::import, "crate::net::tcp::Stream", "src/net/tcp.rs", true},
      {Language::rust, "src/main.rs", RelationKind::import, "crate::net::Stream", "src/net.rs", true},
      {Language::rust, "src/main.rs", RelationKind::import, "std::fmt", "src/fmt.rs", false},
      {Language::shell, "bin/run.sh", RelationKind::include, "lib/common.sh", "lib/common.sh", true},
      {Language::shell, "bin/run.sh", RelationKind::include, "common.sh", "bin/common.sh", true},
      {Language::shell, "bin/run.sh", RelationKind::include, "$DIR/env.sh", "bin/env.sh", true},
      {Language::shell, "bin/run.sh", RelationKind::include, "${HERE}/../lib/a.sh", "lib/a.sh", true},
      {Language::shell, "x.sh", RelationKind::include, "/etc/profile", "etc/profile", false},
      {Language::shell, "bin/run.sh", RelationKind::include, "~/.local", "bin/.local", false},
  };
  for (const Case& c : cases) {
    EXPECT_EQ(include_resolves(c.language, c.from, c.kind, c.target, c.path), c.resolves) << c.from << ": " << c.target << " -> " << c.path;
  }
}

// Another type with an `open`, a free function of the name, and one file that uses all three.
void add_rivals(World& w) {
  w.files.put(kRoot + "/io/file.h",
              "namespace io {\n"
              "struct File {\n"
              "  bool open();\n"
              "};\n"
              "bool open(const char* path);\n"
              "}  // namespace io\n");
  w.files.put(kRoot + "/io/copy.cpp",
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
}

// A receiver is typed only from definitions in its own language: a TypeScript local named `api`
// is never a C++ field named `api`, so its call is not left out as another's (Ilmarinen's whoami).
TEST(Refs, AReceiverTakesNoTypeFromAnotherLanguage) {
  World w;
  w.files.put(kRoot + "/web/api.ts", "export class Api {\n  whoami(): string { return \"\"; }\n}\n");
  w.files.put(kRoot + "/web/screen.ts", "function screen() {\n  const api = use<Api>();\n  return api.whoami();\n}\n");
  w.files.put(kRoot + "/svc/fixture.cpp",
              "struct Service {};\n"
              "struct Fixture {\n"
              "  std::shared_ptr<Service> api;\n"
              "};\n");
  const auto out = w.run({.target = "Api.whoami", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 1u) << out.text;
  EXPECT_EQ(out.text.find("left out"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("  3  screen  return api.whoami();\n"), std::string::npos) << out.text;
}

// A bare receiver is a local, or a field of the type the use is in: never a field of an unrelated
// type that happens to share its name (43, within one language).
TEST(Refs, ABareReceiverIsNoUnrelatedTypesField) {
  World w;
  w.files.put(kRoot + "/web/api.ts", "export class Api {\n  whoami(): string { return \"\"; }\n}\n");
  w.files.put(kRoot + "/web/screen.ts", "function screen() {\n  const api = use<Api>();\n  return api.whoami();\n}\n");
  w.files.put(kRoot + "/web/fixture.ts", "class Service {}\nclass Fixture {\n  api: Service;\n}\n");
  auto out = w.run({.target = "Api.whoami", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 1u) << out.text;
  EXPECT_EQ(out.text.find("left out"), std::string::npos) << out.text;

  w.files.put(kRoot + "/svc/api.h", "struct Api {\n  int whoami();\n};\nstruct Service {};\nstruct Fixture {\n  Service api;\n};\n");
  w.files.put(kRoot + "/svc/screen.cpp", "#include \"svc/api.h\"\nint screen() {\n  auto api = make();\n  return api.whoami();\n}\n");
  out = w.run({.target = "Api::whoami", .kind = RefsKind::callers, .paths = {"svc"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 1u) << out.text;
  EXPECT_EQ(out.text.find("left out"), std::string::npos) << out.text;
}

// A call of a parameter or a local is the local's: never another file's definition of the name,
// not even by name, and its callee says "local" (68 and 13, Tenkai's ServerFinder.open, whose
// `resolve` is the parameter of the arrow given to a Promise).
// A function in an anonymous namespace is its file's own: two files' `(anonymous)::hex` are two
// functions, and a call reaches the one of its own file, never the other (Tir ML, 0.1.6:
// WorldJob::report's `hex` was given as converse.cpp's).
TEST(Refs, AnAnonymousNamespaceFunctionIsItsOwnFiles) {
  World w;
  w.files.put(kRoot + "/jobs/converse.cpp", "namespace {\nint hex(int v) { return v; }\n}\nint converse() { return hex(1); }\n");
  w.files.put(kRoot + "/jobs/world.cpp", "namespace {\nint hex(long v) { return 0; }\n}\nint report() { return hex(2); }\n");
  auto out = w.run({.target = "report", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 name called by report  (jobs/world.cpp:4)\n"
            "  hex  4  jobs/world.cpp:2  (anonymous)::hex\n")
      << out.text;
  out = w.run({.target = "hex", .kind = RefsKind::callers, .paths = {"jobs/world.cpp"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.find("converse"), std::string::npos) << out.text;
}

// A CMake target is used where a target command names it (Nightcap 64: "no references" to
// nightcap_warnings against 8 uses), each use on its own line, the keywords not names.
TEST(Refs, ACMakeTargetIsUsedWhereTargetCommandsNameIt) {
  World w;
  w.files.put(kRoot + "/CMakeLists.txt",
              "add_library(warnings INTERFACE)\n"
              "target_compile_options(warnings INTERFACE -Wall)\n"
              "add_executable(node main.cpp)\n"
              "target_link_libraries(node\n"
              "  PRIVATE\n"
              "    warnings\n"
              "    Threads::Threads)\n"
              "add_dependencies(node warnings)\n"
              "message(STATUS \"warnings\")\n");
  w.files.put(kRoot + "/tools/CMakeLists.txt", "add_executable(tool t.cpp)\ntarget_link_libraries(tool PRIVATE warnings)\n");
  const auto out = w.run({.target = "warnings"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "4 references to warnings  (CMakeLists.txt:1)\n"
            "CMakeLists.txt\n"
            "  2  target_compile_options(warnings INTERFACE -Wall)\n"
            "  6  warnings\n"
            "  8  add_dependencies(node warnings)\n"
            "tools/CMakeLists.txt\n"
            "  2  target_link_libraries(tool PRIVATE warnings)\n")
      << out.text;
}

// The text does not choose between overloads, so a resolved answer on a name with several says it
// merged them (Tir ML's split_words); a declaration and its definition are one, whatever their
// parameters are named or defaulted to.
TEST(Refs, MergedOverloadsAreSaid) {
  World w;
  w.files.put(kRoot + "/t/search.h", "namespace t {\nvoid split(int text, const F<bool(int)>& word);\nvoid once(int fd = 0);\n}\n");
  w.files.put(kRoot + "/t/splitter.h", "namespace t {\nvoid split(int text, const F<void(char)>& word);\nint split(int text);\n}\n");
  w.files.put(
      kRoot + "/t/splitter.cpp",
      "#include \"t/splitter.h\"\nnamespace t {\nvoid split(int s, const F<void(char)>& w) {}\nint split(int) { return 0; }\nvoid once(int peer) {}\n}\n");
  w.files.put(kRoot + "/t/use.cpp", "#include \"t/search.h\"\n#include \"t/splitter.h\"\nvoid u() { t::split(1, f); t::split(2); t::once(); }\n");
  auto out = w.run({.target = "t::split", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.substr(0, out.text.find('\n')),
            "2 calls to t::split (3 overloads, not told apart)  (t/search.h:2, t/splitter.cpp:3, t/splitter.cpp:4, ...)")
      << out.text;
  out = w.run({.target = "t::once", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.substr(0, out.text.find('\n')), "1 call to t::once  (t/search.h:3, t/splitter.cpp:5)") << out.text;
}

TEST(Refs, ACallOfAParameterOrALocalIsLocal) {
  World w;
  w.files.put(kRoot + "/lib/finder.ts",
              "export class Finder {\n"
              "  open(): Promise<number> {\n"
              "    return new Promise((resolve) => {\n"
              "      const finish = (n: number) => resolve(n)\n"
              "      finish(1)\n"
              "    })\n"
              "  }\n"
              "  each(done: () => void, ...rest: Array<() => void>): void {\n"
              "    done()\n"
              "    for (const step of rest) step()\n"
              "  }\n"
              "}\n");
  w.files.put(kRoot + "/tools/shadows.ts",
              "const resolve = (name: string) => name\n"
              "const finish = () => 0\n"
              "const done = () => 0\n"
              "const step = () => 0\n");
  w.files.put(kRoot + "/web/plain.js", "function later(cb, { then }) {\n  cb()\n  then()\n}\n");
  w.files.put(kRoot + "/web/then.js", "function then() {}\nfunction cb() {}\n");
  auto out = w.run({.target = "Finder.open", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "3 names called by Finder.open  (lib/finder.ts:2-7)\n"
            "  Promise  3  not defined in the index\n"
            "  resolve  4  local\n"
            "  finish   5  local\n")
      << out.text;
  out = w.run({.target = "Finder.each", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.find("shadows"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("  done  9   local\n"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("  step  10  local\n"), std::string::npos) << out.text;
  out = w.run({.target = "later", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.find("then.js"), std::string::npos) << out.text;
  for (const char* target : {"resolve", "finish"}) {
    out = w.run({.target = target, .kind = RefsKind::callers});
    ASSERT_TRUE(out.ok) << out.error;
    EXPECT_EQ(out.text.find("finder.ts"), std::string::npos) << target << "\n" << out.text;
  }

  w.files.put(kRoot + "/svc/run.cpp", "void done();\nvoid run(std::function<void()> done) {\n  done();\n}\n");
  out = w.run({.target = "run", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 name called by run  (svc/run.cpp:2-4)\n"
            "  done  3  local\n")
      << out.text;
}

// A call inside a method of the same name, on a callback's parameter, is no recursion and no
// other language's: it is in the caller lists of both definitions, by name (37, Forest Quest).
TEST(Refs, ACallbackParameterCallIsListed) {
  World w;
  w.files.put(kRoot + "/web/keeper.ts", "export class Keeper {\n  tend(at: number): void {}\n}\n");
  w.files.put(kRoot + "/web/game.ts",
              "class Game {\n"
              "  keepers: Keeper[] = []\n"
              "  tend(): void {\n"
              "    this.keepers.map((k, place) => k.tend(place))\n"
              "  }\n"
              "}\n");
  w.files.put(kRoot + "/game/forest.h", "struct Spot {};\nstruct Forest {\n  Spot k;\n};\n");
  for (const char* target : {"Keeper.tend", "Game.tend"}) {
    const auto out = w.run({.target = target, .kind = RefsKind::callers});
    ASSERT_TRUE(out.ok) << out.error;
    EXPECT_NE(out.text.find("  4  Game.tend  this.keepers.map((k, place) => k.tend(place))\n"), std::string::npos) << target << "\n" << out.text;
  }
}

// With one definition of a name, a call the rules rule out (its receiver is of a type without the
// name) is no other definition's: it is counted as something else of that name (43, 50).
TEST(Refs, AUseRuledOutWithOneDefinitionIsNotAnothers) {
  World w;
  w.files.put(kRoot + "/io/pipe.cpp",
              "#include \"net/session.h\"\n"
              "struct Pipe {};\n"
              "void drain(Pipe& p, net::Session& s) {\n"
              "  p.open(\"x\");\n"
              "  s.open(\"y\");\n"
              "}\n");
  const auto out = w.run({.target = "Session::open", .kind = RefsKind::callers, .paths = {"io"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to net::Session::open  (net/session.h:5); 1 call to something else named `open` left out\n"
            "io/pipe.cpp\n"
            "  5  drain  s.open(\"y\");\n");
}

// The design: a use is resolved by the scope rules where they can decide and is otherwise matched
// by name, each hit marked as one or the other. A call on a receiver of the target's type is the
// target's; one on another known type, or through another scope, is left out and counted; one on
// a receiver whose type is not written is matched by name only, and listed apart.
TEST(Refs, ResolvesACallByItsReceiver) {
  World w;
  add_rivals(w);
  auto out = w.run({.target = "Session::open", .kind = RefsKind::callers, .paths = {"io"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 2u);
  EXPECT_EQ(out.text,
            "1 call to net::Session::open  (net/session.h:5); 1 more matched by name only; 2 calls to other `open`s left out\n"
            "io/copy.cpp\n"
            "  7  copy  to->open(\"x\");\n"
            "matched by name only:\n"
            "io/copy.cpp\n"
            "  8  copy  other.open();\n");
  out = w.run({.target = "File::open", .kind = RefsKind::callers, .paths = {"io"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to io::File::open  (io/file.h:3); 1 more matched by name only; 2 calls to other `open`s left out\n"
            "io/copy.cpp\n"
            "  6  copy  from.open();\n"
            "matched by name only:\n"
            "io/copy.cpp\n"
            "  8  copy  other.open();\n");
}

// A shell call is to its own file's function, else to one a sourced file defines: two scripts that
// each define `log` are not each other's callers (40, AthenaSIP). A script that defines none and
// sources none may be sourced by either, so its call is matched by name.
TEST(Refs, AShellCallIsItsOwnFilesOrASourcedFiles) {
  World w;
  w.files.put(kRoot + "/bin/a.sh", "log() { echo a; }\nlog start\n");
  w.files.put(kRoot + "/bin/b.sh", "log() { echo b; }\nlog start\n");
  w.files.put(kRoot + "/bin/c.sh", "source \"$(dirname \"$0\")/a.sh\"\nlog go\n");
  w.files.put(kRoot + "/bin/d.sh", "log free\n");
  const auto out = w.run({.target = "log", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "3 calls to log, which names 2 definitions; 1 more matched by name only\n"
            "to log  (bin/a.sh:1):\n"
            "bin/a.sh\n"
            "  2  log start\n"
            "bin/c.sh\n"
            "  2  log go\n"
            "to log  (bin/b.sh:1):\n"
            "bin/b.sh\n"
            "  2  log start\n"
            "matched by name only:\n"
            "bin/d.sh\n"
            "  1  log free\n");
}

// The resolved calls of a name with several definitions are grouped by the one each resolves to,
// so `refs callers stop` says what each call stops (55, Dannan).
TEST(Refs, GroupsResolvedCallsByTheirDefinition) {
  World w;
  add_rivals(w);
  const auto out = w.run({.target = "open", .kind = RefsKind::callers, .paths = {"io"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "3 calls to open, which names 3 definitions; 1 more matched by name only\n"
            "to io::File::open  (io/file.h:3):\n"
            "io/copy.cpp\n"
            "  6  copy  from.open();\n"
            "to io::open  (io/file.h:5):\n"
            "io/copy.cpp\n"
            "  9  copy  return io::open(\"p\");\n"
            "to net::Session::open  (net/session.h:5):\n"
            "io/copy.cpp\n"
            "  7  copy  to->open(\"x\");\n"
            "matched by name only:\n"
            "io/copy.cpp\n"
            "  8  copy  other.open();\n");
}

void add_tcp(World& w) {
  w.files.put(kRoot + "/net/tcp.h",
              "#include \"session.h\"\n"
              "namespace net {\n"
              "class Tcp : public Session {\n"
              " public:\n"
              "  bool open(const char* peer);\n"
              "  bool again() { return open(\"e\"); }\n"
              "};\n"
              "}  // namespace net\n");
}

// A call through a base is a call of the method the receiver's type declares, and `callees` names
// that one. It reaches an override only if the call is dispatched, which the text does not say:
// the override's callers hold it apart, marked, after the calls that are surely its own. The
// override hides the base's method inside the deriving class.
TEST(Refs, MarksACallThroughABase) {
  World w;
  add_tcp(w);
  auto out = w.run({.target = "connect", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 name called by net::connect  (net/dialer.cpp:3-6)\n"
            "  open  4, 5  net/session.h:5  net::Session::open\n");
  out = w.run({.target = "Tcp::open", .kind = RefsKind::callers, .paths = {"net"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 5u);
  EXPECT_EQ(out.text,
            "1 call to net::Tcp::open  (net/tcp.h:5); 4 more through a base\n"
            "net/tcp.h\n"
            "  6  Tcp  bool again() { return open(\"e\"); }\n"
            "through a base:\n"
            "net/dialer.cpp\n"
            "  4  connect  session.open(\"a\");\n"
            "  5  connect  return session.open(\"b\") ? session.open(\"c\") : 0;  (2 calls)\n"
            "  8  retry    s->open(\"d\");\n");
  out = w.run({.target = "Tcp::open", .kind = RefsKind::callers, .paths = {"net/dialer.cpp"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "no calls to net::Tcp::open  (net/tcp.h:5); 4 through a base\n"
            "net/dialer.cpp\n"
            "  4  connect  session.open(\"a\");\n"
            "  5  connect  return session.open(\"b\") ? session.open(\"c\") : 0;  (2 calls)\n"
            "  8  retry    s->open(\"d\");\n");
  out = w.run({.target = "Session::open", .kind = RefsKind::callers, .paths = {"net/tcp.h"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 0u);
  EXPECT_EQ(out.text, "no calls to net::Session::open  (net/session.h:5); 1 call to another `open` left out\n");
}

// A member a type inherits and does not declare again is its base's: a call on the deriving type
// resolves to the base's definition, and one on a type that declares its own does not.
TEST(Refs, ResolvesAnInheritedMember) {
  World w;
  add_tcp(w);
  w.files.put(kRoot + "/net/udp.h",
              "#include \"tcp.h\"\n"
              "namespace net {\n"
              "class Udp : public Session {\n"
              " public:\n"
              "  int port();\n"
              "  bool again() { return open(\"z\"); }\n"
              "};\n"
              "void send(Udp& u, Tcp& t) {\n"
              "  u.open(\"x\");\n"
              "  t.open(\"y\");\n"
              "}\n"
              "}  // namespace net\n");
  auto out = w.run({.target = "Session::open", .kind = RefsKind::callers, .paths = {"net/udp.h"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "2 calls to net::Session::open  (net/session.h:5); 1 call to another `open` left out\n"
            "net/udp.h\n"
            "  6  Udp   bool again() { return open(\"z\"); }\n"
            "  9  send  u.open(\"x\");\n");
  out = w.run({.target = "Tcp::open", .kind = RefsKind::callers, .paths = {"net/udp.h"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to net::Tcp::open  (net/tcp.h:5); 2 calls to other `open`s left out\n"
            "net/udp.h\n"
            "  10  send  t.open(\"y\");\n");
}

// A free function is never called through a receiver, so those calls are another `open`'s; a
// qualifier that ends its scope resolves it.
TEST(Refs, ResolvesAFreeFunctionByItsQualifier) {
  World w;
  add_rivals(w);
  const auto out = w.run({.target = "io::open", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 1u);
  EXPECT_EQ(out.text,
            "1 call to io::open  (io/file.h:5); 8 calls to other `open`s left out\n"
            "io/copy.cpp\n"
            "  9  copy  return io::open(\"p\");\n");
}

// `this` is the type the use is in, and a field's declared type is its receiver's.
TEST(Refs, ResolvesThroughThisAndAField) {
  World w;
  add_rivals(w);
  w.files.put(kRoot + "/net/pool.h",
              "#include \"session.h\"\n"
              "#include \"io/file.h\"\n"
              "namespace net {\n"
              "class Pool {\n"
              " public:\n"
              "  bool open(int n);\n"
              "  bool start() { return this->open(1); }\n"
              "  bool dial() { return _session.open(\"p\"); }\n"
              "  bool spill() { return _file->open(); }\n"
              " private:\n"
              "  Session _session;\n"
              "  io::File* _file;\n"
              "};\n"
              "}  // namespace net\n");
  auto out = w.run({.target = "Pool::open", .kind = RefsKind::callers, .paths = {"net/pool.h"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to net::Pool::open  (net/pool.h:6); 2 calls to other `open`s left out\n"
            "net/pool.h\n"
            "  7  Pool  bool start() { return this->open(1); }\n");
  out = w.run({.target = "Session::open", .kind = RefsKind::callers, .paths = {"net/pool.h"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to net::Session::open  (net/session.h:5); 2 calls to other `open`s left out\n"
            "net/pool.h\n"
            "  8  Pool  bool dial() { return _session.open(\"p\"); }\n");
  out = w.run({.target = "File::open", .kind = RefsKind::callers, .paths = {"net/pool.h"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to io::File::open  (io/file.h:3); 2 calls to other `open`s left out\n"
            "net/pool.h\n"
            "  9  Pool  bool spill() { return _file->open(); }\n");
}

// A receiver of a type the index does not define, and that the language's library does, is no
// definition of ours.
TEST(Refs, LeavesOutALibraryType) {
  World w;
  w.files.put(kRoot + "/tally.cpp",
              "#include <set>\n"
              "struct Tally {\n"
              "  int count();\n"
              "};\n"
              "int total(std::set<int>& seen, Tally& tally) {\n"
              "  int n = seen.count(1);\n"
              "  return n + tally.count();\n"
              "}\n");
  const auto out = w.run({.target = "Tally::count", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to Tally::count  (tally.cpp:3); 1 call to something else named `count` left out\n"
            "tally.cpp\n"
            "  7  total  return n + tally.count();\n");
}

// `using X = Y` is followed to the type it names.
TEST(Refs, FollowsAnAlias) {
  World w;
  add_rivals(w);
  w.files.put(kRoot + "/net/link.h",
              "#include \"session.h\"\n"
              "namespace net {\n"
              "using Link = Session;\n"
              "bool ring(Link& link) {\n"
              "  return link.open(\"q\");\n"
              "}\n"
              "}  // namespace net\n");
  auto out = w.run({.target = "Session::open", .kind = RefsKind::callers, .paths = {"net/link.h"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to net::Session::open  (net/session.h:5)\n"
            "net/link.h\n"
            "  5  ring  return link.open(\"q\");\n");
  out = w.run({.target = "File::open", .kind = RefsKind::callers, .paths = {"net/link.h"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no calls to io::File::open  (io/file.h:3); 1 call to another `open` left out\n");
}

// Two definitions a qualifier fits alike: the one the use's file includes is meant.
TEST(Refs, DecidesBetweenRivalsByWhatTheFileIncludes) {
  World w;
  w.files.put(kRoot + "/a/util.h", "namespace a {\nnamespace util {\nbool open(const char* path);\n}\n}\n");
  w.files.put(kRoot + "/b/util.h", "namespace b {\nnamespace util {\nbool open(const char* path);\n}\n}\n");
  w.files.put(kRoot + "/use.cpp",
              "#include \"a/util.h\"\n"
              "namespace a {\n"
              "bool go() {\n"
              "  return util::open(\"x\");\n"
              "}\n"
              "}\n");
  auto out = w.run({.target = "a::util::open", .kind = RefsKind::callers, .paths = {"use.cpp"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to a::util::open  (a/util.h:3)\n"
            "use.cpp\n"
            "  4  go  return util::open(\"x\");\n");
  out = w.run({.target = "b::util::open", .kind = RefsKind::callers, .paths = {"use.cpp"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no calls to b::util::open  (b/util.h:3); 1 call to another `open` left out\n");
}

// A bare call to a free function: the definition in the scope around the call, else the one the
// file includes; with both included, or neither, the text does not say.
TEST(Refs, ResolvesABareCallByScopeAndIncludes) {
  World w;
  w.files.put(kRoot + "/a/log.h", "namespace a {\nvoid emit(int level);\n}\n");
  w.files.put(kRoot + "/b/log.h", "namespace b {\nvoid emit(int level);\n}\n");
  w.files.put(kRoot + "/one.cpp", "#include \"a/log.h\"\nusing namespace a;\nvoid one() {\n  emit(1);\n}\n");
  w.files.put(kRoot + "/both.cpp", "#include \"a/log.h\"\n#include \"b/log.h\"\nvoid both() {\n  emit(2);\n}\n");
  w.files.put(kRoot + "/none.cpp", "void none() {\n  emit(3);\n}\n");
  w.files.put(kRoot + "/within.cpp", "#include \"a/log.h\"\n#include \"b/log.h\"\nnamespace b {\nvoid within() {\n  emit(4);\n}\n}\n");
  auto out = w.run({.target = "a::emit", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 4u);
  EXPECT_EQ(out.text,
            "1 call to a::emit  (a/log.h:2); 3 more matched by name only\n"
            "one.cpp\n"
            "  4  one  emit(1);\n"
            "matched by name only:\n"
            "both.cpp\n"
            "  4  both  emit(2);\n"
            "none.cpp\n"
            "  2  none  emit(3);\n"
            "within.cpp\n"
            "  5  within  emit(4);\n");
  out = w.run({.target = "b::emit", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to b::emit  (b/log.h:2); 2 more matched by name only; 1 call to another `emit` left out\n"
            "within.cpp\n"
            "  5  within  emit(4);\n"
            "matched by name only:\n"
            "both.cpp\n"
            "  4  both  emit(2);\n"
            "none.cpp\n"
            "  2  none  emit(3);\n");
}

// `callees` says which definition each call is of, a row for each; where the text does not
// decide, the candidates it could be.
TEST(Refs, NamesTheCandidatesOfACallMatchedByName) {
  World w;
  add_rivals(w);
  const auto out = w.run({.target = "copy", .kind = RefsKind::callees});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "2 names called by io::copy  (io/copy.cpp:4-10)\n"
            "  make  5  not defined in the index\n"
            "  open  6  io/file.h:3  io::File::open\n"
            "  open  7  net/session.h:5  net::Session::open\n"
            "  open  8  by name: io/file.h:3  io::File::open; net/session.h:5  net::Session::open\n"
            "  open  9  io/file.h:5  io::open\n");
}

// A cut answer keeps the resolved hits: those matched by name only come last, whatever their path.
TEST(Refs, CutsTheHitsMatchedByNameFirst) {
  World w;
  std::string many = "void run() {\n  auto s = make();\n";
  for (int i = 0; i < 200; ++i) many += "  s.open(\"" + std::to_string(i) + "\");\n";
  many += "}\n";
  w.files.put(kRoot + "/a/many.cpp", many);
  const auto out = w.run({.target = "Session::open", .kind = RefsKind::callers, .budget = 150});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 205u);
  EXPECT_EQ(out.text.find("5 calls to net::Session::open  (net/session.h:5); 200 more matched by name only\n"), 0u) << out.text;
  EXPECT_NE(out.text.find("  8  retry    s->open(\"d\");\n"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("  4  TEST(Session, OpensOnce)  EXPECT_TRUE(session.open(\"peer\"));\n"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("more not shown; narrow with a path or raise budget"), std::string::npos) << out.text;
  EXPECT_LT(out.text.size(), 900u);
}

// `::open` is the global scope's, never a member: not the method it is called in, and the global
// definition when the index has one.
TEST(Refs, AGlobalNameIsNoMember) {
  World w;
  w.files.put(kRoot + "/net/session.cpp",
              "#include \"session.h\"\n"
              "namespace net {\n"
              "bool Session::open(const char* peer) {\n"
              "  int fd = ::open(peer);\n"
              "  return fd > 0 && open(peer);\n"
              "}\n"
              "}  // namespace net\n");
  auto out = w.run({.target = "Session::open", .kind = RefsKind::callers, .paths = {"net/session.cpp"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to net::Session::open  (net/session.cpp:3, net/session.h:5); 1 call to something else named `open` left out\n"
            "net/session.cpp\n"
            "  5  Session::open  return fd > 0 && open(peer);\n");
  out = w.run({.target = "Session::open", .kind = RefsKind::callees, .paths = {"net/session.cpp"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 name called by net::Session::open  (net/session.cpp:3-6)\n"
            "  open  4  not defined in the index\n"
            "  open  5  net/session.cpp:3  net::Session::open\n");
  w.files.put(kRoot + "/posix.h", "int open(const char* path);\n");
  out = w.run({.target = "Session::open", .kind = RefsKind::callees, .paths = {"net/session.cpp"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 name called by net::Session::open  (net/session.cpp:3-6)\n"
            "  open  4  posix.h:1  open\n"
            "  open  5  net/session.cpp:3  net::Session::open\n");
}

// The project's own code first, then its tests, then vendored code, each in path order, so that
// a cut drops the hits that matter least.
TEST(Refs, ListsOwnCodeBeforeTestsAndVendoredCode) {
  World w;
  w.files.put(kRoot + "/a_test.cpp", "#include \"net/session.h\"\nvoid check(net::Session& s) {\n  s.open(\"t\");\n}\n");
  w.files.put(kRoot + "/third_party/lib/use.cpp", "#include \"net/session.h\"\nvoid vend(net::Session& s) {\n  s.open(\"v\");\n}\n");
  w.files.put(kRoot + "/zed/last.cpp", "#include \"net/session.h\"\nvoid last(net::Session& s) {\n  s.open(\"z\");\n}\n");
  const auto out = w.run({.target = "Session::open", .kind = RefsKind::callers});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 8u);
  const std::vector<std::string> order = {"\nnet/dialer.cpp\n", "\nzed/last.cpp\n", "\na_test.cpp\n", "\ntest/session_test.cpp\n",
                                          "\nthird_party/lib/use.cpp\n"};
  std::size_t last = 0;
  for (const auto& file : order) {
    const auto at = out.text.find(file);
    ASSERT_NE(at, std::string::npos) << file << out.text;
    EXPECT_GT(at, last) << file << out.text;
    last = at;
  }

  const auto includes = w.run({.target = "net/session.h", .kind = RefsKind::includes});
  ASSERT_TRUE(includes.ok) << includes.error;
  EXPECT_EQ(includes.text,
            "5 files include or import net/session.h, resolved by path\n"
            "net/dialer.cpp:1           net/session.h\n"
            "zed/last.cpp:1             net/session.h\n"
            "a_test.cpp:1               net/session.h\n"
            "test/session_test.cpp:1    net/session.h\n"
            "third_party/lib/use.cpp:1  net/session.h\n");
}

// A cut that falls only on tests says so: every call in the project's own code was shown.
TEST(Refs, SaysWhereTheHitsItCutStand) {
  World w;
  std::string many = "#include \"net/session.h\"\nvoid check(net::Session& s) {\n";
  for (int i = 0; i < 40; ++i) many += "  s.open(\"t" + std::to_string(i) + "\");\n";
  w.files.put(kRoot + "/a_test.cpp", many + "}\n");
  const auto out = w.run({.target = "Session::open", .kind = RefsKind::callers, .budget = 50});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.hits, 45u);
  EXPECT_NE(out.text.find("net/dialer.cpp\n"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("s->open(\"d\");"), std::string::npos) << out.text;
  EXPECT_TRUE(out.text.ends_with(" more not shown, all in tests; narrow with a path or raise budget\n")) << out.text;
}

// A receiver is a chain: fields, a method's returned reference, a subscript, a smart pointer, a
// local taken from its initialiser, a lambda's init-capture and a range-for's element (b: Dagda
// `hold->node`, Dannan `owner.agreement->`, Forest Quest `_p.felled.` and its range-for,
// tomcully.com `self = shared_from_this()`, Macha `live_api().`). Each pair of rivals shares a
// name, so only the chain decides.
void add_chains(World& w) {
  w.files.put(kRoot + "/chain/parts.h",
              "#include <memory>\n"
              "#include <span>\n"
              "#include <vector>\n"
              "namespace g {\n"
              "class Felled { public: void restore(int n); };\n"
              "class Crops { public: void restore(int n); };\n"
              "class Live { public: int handle(int r); };\n"
              "class Other { public: int handle(int r); };\n"
              "class Services { public: Live& live(); Other& other(); };\n"
              "class Keeper { public: void tend(int n); };\n"
              "class Hedger { public: void tend(int n); };\n"
              "struct Parts { Felled& felled; Crops& crops; std::span<Keeper* const> keepers; };\n"
              "class Node;\n"
              "struct Health { Node* node; };\n"
              "class Node : public std::enable_shared_from_this<Node> {\n"
              " public:\n"
              "  void report();\n"
              "  void open();\n"
              " private:\n"
              "  std::shared_ptr<Health> _health;\n"
              "  Parts _p;\n"
              "  std::unique_ptr<Services> _services;\n"
              "};\n"
              "class Pump { public: void report(); };\n"
              "}  // namespace g\n");
  w.files.put(kRoot + "/chain/node.cpp",
              "#include \"parts.h\"\n"
              "namespace g {\n"
              "void Node::open() {\n"
              "  _p.felled.restore(1);\n"
              "  _p.crops.restore(2);\n"
              "  _p.keepers[0]->tend(3);\n"
              "  _services->live().handle(4);\n"
              "  _services->other().handle(5);\n"
              "  auto self = shared_from_this();\n"
              "  self->_health->node->report();\n"
              "  run([hold = _health] { hold->node->report(); });\n"
              "  std::vector<std::unique_ptr<Felled>> all;\n"
              "  for (const auto& f : all) f->restore(6);\n"
              "  run([self = shared_from_this()] { self->_p.crops.restore(7); });\n"
              "}\n"
              "}  // namespace g\n");
  w.files.put(kRoot + "/chain/owner_test.cpp",
              "#include \"parts.h\"\n"
              "struct Owner { std::unique_ptr<g::Felled> felled; };\n"
              "TEST(Owner, Restores) {\n"
              "  Owner owner;\n"
              "  owner.felled->restore(8);\n"
              "}\n");
}

TEST(Refs, ResolvesThroughAReceiverChain) {
  World w;
  add_chains(w);
  auto out = w.run({.target = "g::Felled::restore", .kind = RefsKind::callers, .paths = {"chain"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "3 calls to g::Felled::restore  (chain/parts.h:5); 2 calls to other `restore`s left out\n"
            "chain/node.cpp\n"
            "   4  Node::open  _p.felled.restore(1);\n"
            "  13  Node::open  for (const auto& f : all) f->restore(6);\n"
            "chain/owner_test.cpp\n"
            "  5  TEST(Owner, Restores)  owner.felled->restore(8);\n");
  out = w.run({.target = "g::Crops::restore", .kind = RefsKind::callers, .paths = {"chain"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "2 calls to g::Crops::restore  (chain/parts.h:6); 3 calls to other `restore`s left out\n"
            "chain/node.cpp\n"
            "   5  Node::open  _p.crops.restore(2);\n"
            "  14  Node::open  run([self = shared_from_this()] { self->_p.crops.restore(7); });\n");
  out = w.run({.target = "g::Keeper::tend", .kind = RefsKind::callers, .paths = {"chain"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to g::Keeper::tend  (chain/parts.h:10)\n"
            "chain/node.cpp\n"
            "  6  Node::open  _p.keepers[0]->tend(3);\n");
  out = w.run({.target = "g::Live::handle", .kind = RefsKind::callers, .paths = {"chain"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to g::Live::handle  (chain/parts.h:7); 1 call to another `handle` left out\n"
            "chain/node.cpp\n"
            "  7  Node::open  _services->live().handle(4);\n");
  out = w.run({.target = "g::Node::report", .kind = RefsKind::callers, .paths = {"chain"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "2 calls to g::Node::report  (chain/parts.h:17)\n"
            "chain/node.cpp\n"
            "  10  Node::open  self->_health->node->report();\n"
            "  11  Node::open  run([hold = _health] { hold->node->report(); });\n");
}

// Types of one name in different files are different types: a field's type is read from the
// definition in the use's own file (Macha: a `struct Rig` in each test's anonymous namespace).
TEST(Refs, AFieldIsReadFromItsOwnFilesType) {
  World w;
  add_chains(w);
  w.files.put(kRoot + "/rig/live_test.cpp",
              "#include \"../chain/parts.h\"\n"
              "namespace {\n"
              "struct Rig {\n"
              "  g::Live api;\n"
              "  int ask(int r) {\n"
              "    return api.handle(r);\n"
              "  }\n"
              "};\n"
              "}  // namespace\n");
  w.files.put(kRoot + "/rig/other_test.cpp",
              "#include \"../chain/parts.h\"\n"
              "namespace {\n"
              "struct Rig {\n"
              "  g::Other api;\n"
              "  int ask(int r) {\n"
              "    return api.handle(r);\n"
              "  }\n"
              "};\n"
              "}  // namespace\n");
  auto out = w.run({.target = "g::Live::handle", .kind = RefsKind::callers, .paths = {"rig"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to g::Live::handle  (chain/parts.h:7); 1 call to another `handle` left out\n"
            "rig/live_test.cpp\n"
            "  6  Rig::ask  return api.handle(r);\n");
  out = w.run({.target = "g::Other::handle", .kind = RefsKind::callers, .paths = {"rig"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "1 call to g::Other::handle  (chain/parts.h:8); 1 call to another `handle` left out\n"
            "rig/other_test.cpp\n"
            "  6  Rig::ask  return api.handle(r);\n");
}

// A constructor is called from a member or base initialiser, which names the field or the class,
// never the constructor (Macha: NodeRuntime::NodeRuntime from service.cpp:60 and a test rig). A
// line that starts a definition is labelled by what holds it, as grep labels it.
TEST(Refs, AConstructorIsCalledFromMemberAndBaseInitialisers) {
  World w;
  w.files.put(kRoot + "/rt/runtime.h",
              "namespace g {\n"
              "class Runtime {\n"
              " public:\n"
              "  explicit Runtime(int cores);\n"
              "  void run();\n"
              "};\n"
              "}  // namespace g\n");
  w.files.put(kRoot + "/rt/runtime.cpp",
              "#include \"runtime.h\"\n"
              "namespace g {\n"
              "Runtime::Runtime(int cores) {}\n"
              "void Runtime::run() {}\n"
              "}  // namespace g\n");
  w.files.put(kRoot + "/rt/service.h",
              "#include \"runtime.h\"\n"
              "namespace g {\n"
              "class Service {\n"
              " public:\n"
              "  Service();\n"
              " private:\n"
              "  Runtime _runtime;\n"
              "};\n"
              "}  // namespace g\n");
  w.files.put(kRoot + "/rt/service.cpp",
              "#include \"service.h\"\n"
              "namespace g {\n"
              "Service::Service()\n"
              "    : _runtime(4) {}\n"
              "}  // namespace g\n");
  w.files.put(kRoot + "/rt/rig_test.cpp",
              "#include \"runtime.h\"\n"
              "namespace {\n"
              "class Rig : public g::Runtime {\n"
              " public:\n"
              "  Rig() : g::Runtime(2) {}\n"
              "};\n"
              "}  // namespace\n");
  auto out = w.run({.target = "g::Runtime::Runtime", .kind = RefsKind::callers, .paths = {"rt"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text,
            "2 calls to g::Runtime::Runtime  (rt/runtime.cpp:3, rt/runtime.h:4)\n"
            "rt/service.cpp\n"
            "  4  Service::Service  : _runtime(4) {}\n"
            "rt/rig_test.cpp\n"
            "  5  Rig  Rig() : g::Runtime(2) {}\n");
}

// A field held through a pointer is not constructed by its initialiser, and a field of the same
// name in another type is another field.
TEST(Refs, AnInitialiserOfAPointerOrOfAnotherTypesFieldCallsNoConstructor) {
  World w;
  w.files.put(kRoot + "/rt/runtime.h",
              "namespace g {\n"
              "class Runtime {\n"
              " public:\n"
              "  explicit Runtime(int cores);\n"
              "};\n"
              "class Held {\n"
              " public:\n"
              "  Held();\n"
              " private:\n"
              "  Runtime* _runtime;\n"
              "};\n"
              "class Counted {\n"
              " public:\n"
              "  Counted();\n"
              " private:\n"
              "  int _runtime;\n"
              "};\n"
              "}  // namespace g\n");
  w.files.put(kRoot + "/rt/held.cpp",
              "#include \"runtime.h\"\n"
              "namespace g {\n"
              "Held::Held() : _runtime(nullptr) {}\n"
              "Counted::Counted() : _runtime(0) {}\n"
              "}  // namespace g\n");
  auto out = w.run({.target = "g::Runtime::Runtime", .kind = RefsKind::callers, .paths = {"rt"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no calls to g::Runtime::Runtime\n");
}

// A class a module exports by a later statement (`export default Scene`) is not its file's own:
// an importer's uses are its, and are told from another module's class of the same name
// (Tenkai's Scene: 125 uses left out as other `Scene`s).
TEST(Refs, AClassExportedByALaterStatementIsItsImporters) {
  World w;
  w.files.put(kRoot + "/lib/Scene.ts", "export interface SceneOptions { a: number }\nclass Scene {\n  constructor() {}\n}\n\nexport default Scene\n");
  w.files.put(kRoot + "/game/Scene.ts", "export class Scene {\n  run() {}\n}\n");
  w.files.put(kRoot + "/src/stage.ts", "import Scene from '../lib/Scene.ts'\nexport function stage() {\n  return new Scene()\n}\n");
  const auto out = w.run({.target = "Scene", .paths = {"src"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.find("by name only"), std::string::npos) << out.text;
  EXPECT_EQ(out.text.find("left out"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("  3  stage  return new Scene()\n"), std::string::npos) << out.text;
}

// What such a module does not export, by declaration or by statement, stays its own.
TEST(Refs, WhatAModuleExportsByStatementLeavesTheRestItsOwn) {
  World w;
  w.files.put(kRoot + "/lib/a.ts", "class Shown {}\nclass Kept {}\nexport { Shown }\n");
  w.files.put(kRoot + "/lib/b.ts", "export class Kept {}\n");
  w.files.put(kRoot + "/src/use.ts", "import { Kept } from '../lib/b.ts'\nexport function use() {\n  return new Kept()\n}\n");
  const auto out = w.run({.target = "Kept", .paths = {"src"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text.find("by name only"), std::string::npos) << out.text;
  EXPECT_NE(out.text.find("  3  use  return new Kept()\n"), std::string::npos) << out.text;
}

}  // namespace
}  // namespace argus::query

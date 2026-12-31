//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include "argus/core/text.h"
#include "argus/lang/outline.h"
#include "argus/lang/parser.h"
#include "argus/lang/types.h"

namespace argus::lang {
namespace {

using core::Language;

// One line for each symbol: kind, qualified name, lines, the enclosing symbol, the signature.
std::string outline(const core::Structure& structure) {
  std::string out;
  for (const core::Symbol& s : structure.symbols) {
    out += std::string(core::symbol_kind_name(s.kind)) + " " + s.qualified + " " + std::to_string(s.span.first_line) + "-" + std::to_string(s.span.last_line);
    if (s.parent >= 0) out += " in " + structure.symbols.at(static_cast<std::size_t>(s.parent)).qualified;
    out += " | " + s.signature + "\n";
  }
  return out;
}

TEST(Lang, CDefinitions) {
  Parser parser;
  const std::string source =
      "#include <stdio.h>\n"                 // 1
      "#define MAX_LEN 64\n"                 // 2
      "#define SQUARE(x) ((x) * (x))\n"      // 3
      "struct point {\n"                     // 4
      "  int x;\n"                           // 5
      "  int y;\n"                           // 6
      "};\n"                                 // 7
      "typedef struct node {\n"              // 8
      "  struct node *next;\n"               // 9
      "} node_t;\n"                          // 10
      "union value { int i; float f; };\n"   // 11
      "enum colour { RED, GREEN = 2 };\n"    // 12
      "typedef int (*handler)(int code);\n"  // 13
      "static const int limit = 10;\n"       // 14
      "int counter;\n"                       // 15
      "char *dup(const char *s);\n"          // 16
      "static int\n"                         // 17
      "add(int a,\n"                         // 18
      "    int b) {\n"                       // 19
      "  int local = a;\n"                   // 20
      "  return local + b;\n"                // 21
      "}\n";                                 // 22
  EXPECT_EQ(outline(parser.parse(Language::c, source)),
            "macro MAX_LEN 2-2 | #define MAX_LEN 64\n"
            "macro SQUARE 3-3 | #define SQUARE(x) ((x) * (x))\n"
            "struct point 4-7 | struct point\n"
            "field point::x 5-5 in point | int x\n"
            "field point::y 6-6 in point | int y\n"
            "struct node 8-10 | typedef struct node\n"
            "field node::next 9-9 in node | struct node *next\n"
            "type node_t 8-10 | typedef struct node {...} node_t\n"
            "union value 11-11 | union value\n"
            "field value::i 11-11 in value | int i\n"
            "field value::f 11-11 in value | float f\n"
            "enum colour 12-12 | enum colour\n"
            "constant colour::RED 12-12 in colour | RED\n"
            "constant colour::GREEN 12-12 in colour | GREEN = 2\n"
            "type handler 13-13 | typedef int (*handler)(int code)\n"
            "constant limit 14-14 | static const int limit = 10\n"
            "variable counter 15-15 | int counter\n"
            "function dup 16-16 | char *dup(const char *s)\n"
            "function add 17-22 | static int add(int a, int b)\n");
}

TEST(Lang, CppDefinitions) {
  Parser parser;
  const std::string source =
      "namespace net {\n"                                    // 1
      "class Session final : public Base {\n"                // 2
      " public:\n"                                           // 3
      "  Session();\n"                                       // 4
      "  ~Session();\n"                                      // 5
      "  bool open(const Peer& peer, Deadline deadline);\n"  // 6
      "  int size() const { return _size; }\n"               // 7
      "  Session& operator=(const Session&) = delete;\n"     // 8
      " private:\n"                                          // 9
      "  int _size = 0;\n"                                   // 10
      "};\n"                                                 // 11
      "template <typename T>\n"                              // 12
      "struct Box {\n"                                       // 13
      "  T value;\n"                                         // 14
      "};\n"                                                 // 15
      "using Bytes = std::vector<unsigned char>;\n"          // 16
      "enum class State : int { idle, busy };\n"             // 17
      "template <typename T>\n"                              // 18
      "concept Small = sizeof(T) <= 8;\n"                    // 19
      "}  // namespace net\n"                                // 20
      "namespace net::detail {\n"                            // 21
      "inline constexpr int kLimit = 4;\n"                   // 22
      "}\n"                                                  // 23
      "bool net::Session::open(const Peer& peer,\n"          // 24
      "                        Deadline deadline) {\n"       // 25
      "  return true;\n"                                     // 26
      "}\n"                                                  // 27
      "template <typename T>\n"                              // 28
      "T* make(int n) { return new T[n]; }\n";               // 29
  EXPECT_EQ(outline(parser.parse(Language::cpp, source)),
            "namespace net 1-20 | namespace net\n"
            "class net::Session 2-11 in net | class Session final : public Base\n"
            "method net::Session::Session 4-4 in net::Session | Session()\n"
            "method net::Session::~Session 5-5 in net::Session | ~Session()\n"
            "method net::Session::open 6-6 in net::Session | bool open(const Peer& peer, Deadline deadline)\n"
            "method net::Session::size 7-7 in net::Session | int size() const\n"
            "method net::Session::operator= 8-8 in net::Session | Session& operator=(const Session&) = delete\n"
            "field net::Session::_size 10-10 in net::Session | int _size = 0\n"
            "struct net::Box 12-15 in net | struct Box\n"
            "field net::Box::value 14-14 in net::Box | T value\n"
            "alias net::Bytes 16-16 in net | using Bytes = std::vector<unsigned char>\n"
            "enum net::State 17-17 in net | enum class State : int\n"
            "constant net::State::idle 17-17 in net::State | idle\n"
            "constant net::State::busy 17-17 in net::State | busy\n"
            "type net::Small 18-19 in net | concept Small = sizeof(T) <= 8\n"
            "namespace net::detail 21-23 | namespace net::detail\n"
            "constant net::detail::kLimit 22-22 in net::detail | inline constexpr int kLimit = 4\n"
            "method net::Session::open 24-27 | bool net::Session::open(const Peer& peer, Deadline deadline)\n"
            "function make 28-29 | T* make(int n)\n");
}

// A constructor's signature stops before its member initialisers.
TEST(Lang, ConstructorSignatureLeavesOutInitialisers) {
  Parser parser;
  const std::string source =
      "struct Store {\n"
      "  Store(Files& files, std::string root) : _files(files), _root(std::move(root)) {}\n"
      "};\n"
      "Store::Store(Files& files)\n"
      "    : _files(files) {}\n";
  EXPECT_EQ(outline(parser.parse(Language::cpp, source)),
            "struct Store 1-3 | struct Store\n"
            "method Store::Store 2-2 in Store | Store(Files& files, std::string root)\n"
            "method Store::Store 4-5 | Store::Store(Files& files)\n");
}

// A doc comment is the run of comments just above a definition, with no blank line between. A
// comment that trails code on the line above is that code's, not the definition's.
TEST(Lang, DocComments) {
  Parser parser;
  const std::string source =
      "// The header block.\n"                            // 1
      "\n"                                                // 2
      "// Opens the file.\n"                              // 3
      "// Twice.\n"                                       // 4
      "int open(void);\n"                                 // 5
      "int a;  // a note on a\n"                          // 6
      "int b;\n"                                          // 7
      "#define LIMIT 4\n"                                 // 8
      "/* A block comment. */\n"                          // 9
      "struct s {\n"                                      // 10
      "  // The count.\n"                                 // 11
      "  int n;\n"                                        // 12
      "};\n"                                              // 13
      "/// A template.\n"                                 // 14
      "template <typename T> T id(T t) { return t; }\n";  // 15
  std::string out;
  for (const core::Symbol& s : parser.parse(Language::cpp, source).symbols) {
    out += s.qualified + " " + std::to_string(s.doc.first_line) + "-" + std::to_string(s.doc.last_line) + "\n";
  }
  EXPECT_EQ(out,
            "open 3-4\n"
            "a 0-0\n"
            "b 0-0\n"
            "LIMIT 0-0\n"
            "s 9-9\n"
            "s::n 11-11\n"
            "id 14-14\n");
}

// Code broken in the middle of an edit still yields what can be read around the break.
TEST(Lang, ToleratesBrokenCode) {
  Parser parser;
  const std::string source =
      "int first(void) { return 1; }\n"
      "int broken(int a { return a +; }\n"
      "int last(void) { return 3; }\n";
  const std::string out = outline(parser.parse(Language::c, source));
  EXPECT_NE(out.find("function first 1-1"), std::string::npos) << out;
  EXPECT_NE(out.find("function last 3-3"), std::string::npos) << out;
}

// A body a macro names, as GoogleTest's are, is called by the whole call and found by its last
// argument.
TEST(Lang, MacroMadeDefinitions) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp,
                                                 "namespace t {\n"               // 1
                                                 "TEST(Session, OpensOnce) {\n"  // 2
                                                 "  run();\n"                    // 3
                                                 "}\n"                           // 4
                                                 "TEST_F(Fixture, Works) {}\n"   // 5
                                                 "}\n");                         // 6
  const std::string out = outline(structure);
  EXPECT_NE(out.find("function t::TEST(Session, OpensOnce) 2-4 in t | TEST(Session, OpensOnce)\n"), std::string::npos) << out;
  EXPECT_NE(out.find("function t::TEST_F(Fixture, Works) 5-5 in t | TEST_F(Fixture, Works)\n"), std::string::npos) << out;
  ASSERT_EQ(structure.symbols.size(), 3u);
  EXPECT_EQ(structure.symbols[1].name, "OpensOnce");
  EXPECT_EQ(structure.symbols[2].name, "Works");
}

// Every identifier outside a definition's own name is an occurrence, parameters' names included,
// labelled with the innermost definition whose node holds it; the function of a call, or the
// field called, is a call.
TEST(Lang, Occurrences) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp,
                                                 "struct Session {\n"                     // 1
                                                 "  bool open(int peer);\n"               // 2
                                                 "};\n"                                   // 3
                                                 "int connect(Session& s, int peer) {\n"  // 4
                                                 "  s.open(peer);\n"                      // 5
                                                 "  return retry(peer);\n"                // 6
                                                 "}\n");                                  // 7
  std::string out;
  for (const core::Occurrence& o : structure.occurrences) {
    out += o.name + " " + std::to_string(o.line) + (o.role == core::OccurrenceRole::call ? " call" : "") + " in " +
           (o.enclosing >= 0 ? structure.symbols.at(static_cast<std::size_t>(o.enclosing)).qualified : std::string("-")) + "\n";
  }
  EXPECT_EQ(out,
            "peer 2 in Session::open\n"
            "Session 4 in connect\n"
            "s 4 in connect\n"
            "peer 4 in connect\n"
            "s 5 in connect\n"
            "open 5 call in connect\n"
            "peer 5 in connect\n"
            "retry 6 call in connect\n"
            "peer 6 in connect\n");
}

// Each occurrence as "name line [call] in enclosing".
std::string occurrence_lines(const core::Structure& structure) {
  std::string out;
  for (const core::Occurrence& o : structure.occurrences) {
    out += o.name + " " + std::to_string(o.line) + (o.role == core::OccurrenceRole::call ? " call" : "") + " in " +
           (o.enclosing >= 0 ? structure.symbols.at(static_cast<std::size_t>(o.enclosing)).qualified : std::string("-")) + "\n";
  }
  return out;
}

std::string doc_of(const core::Structure& structure, std::string_view qualified) {
  for (const core::Symbol& s : structure.symbols) {
    if (s.qualified == qualified) return std::to_string(s.doc.first_line) + "-" + std::to_string(s.doc.last_line);
  }
  return "absent";
}

void expect_lines(const std::string& out, std::initializer_list<std::string_view> present, std::initializer_list<std::string_view> absent) {
  for (const std::string_view line : present) EXPECT_NE(out.find(std::string(line) + "\n"), std::string::npos) << line << " in\n" << out;
  for (const std::string_view line : absent) EXPECT_EQ(out.find(std::string(line) + "\n"), std::string::npos) << line << " in\n" << out;
}

// The casts and typeid are the language's own operators, not names: no occurrence of them is
// kept, so no answer lists them as calls (Nightcap 66). What they are applied to still is.
TEST(Lang, CppCastsAreNoNames) {
  Parser parser;
  const std::string out = occurrence_lines(parser.parse(Language::cpp,
                                                        "int f(long x, B* b) {\n"
                                                        "  int a = static_cast<int>(x);\n"
                                                        "  auto c = reinterpret_cast<char*>(b);\n"
                                                        "  auto d = dynamic_cast<B*>(b);\n"
                                                        "  auto e = const_cast<const B*>(b);\n"
                                                        "  (void)typeid(*b);\n"
                                                        "  return a;\n"
                                                        "}\n"));
  for (const char* op : {"static_cast", "reinterpret_cast", "dynamic_cast", "const_cast", "typeid"})
    EXPECT_EQ(out.find(op), std::string::npos) << op << " in\n" << out;
  expect_lines(out, {"x 2 in f", "b 3 in f", "b 6 in f"}, {});
}

// Each occurrence as "name line form[ via]": how the name was written, and through what.
std::string written_lines(const core::Structure& structure) {
  std::string out;
  for (const core::Occurrence& o : structure.occurrences) {
    std::string_view form;
    switch (o.form) {
      case core::OccurrenceForm::bare:
        form = "bare";
        break;
      case core::OccurrenceForm::local:
        form = "local";
        break;
      case core::OccurrenceForm::qualified:
        form = "qualified";
        break;
      case core::OccurrenceForm::member:
        form = "member";
        break;
      case core::OccurrenceForm::pointed:
        form = "pointed";
        break;
      case core::OccurrenceForm::typed:
        form = "typed";
        break;
      case core::OccurrenceForm::unknown:
        form = "unknown";
        break;
    }
    out += o.name + " " + std::to_string(o.line) + " " + std::string(form) + (o.via.empty() ? "" : " " + o.via) + "\n";
  }
  return out;
}

// A test macro whose first argument is a string is no function to tree-sitter, which reads a call
// and then a block (Macha's MACHA_FAST_TEST("suite", name), doctest's TEST_CASE("name")). It is
// one definition all the same, named by its last plain argument, or else its string; its locals
// type the uses in it.
TEST(Lang, AMacroMadeDefinitionWithAStringIsOneDefinition) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp,
                                                 "namespace t {\n"                                       // 1
                                                 "MACHA_FAST_TEST(\"live_api\", test_answers_once) {\n"  // 2
                                                 "  Api off(nullptr, [] { return 0; });\n"               // 3
                                                 "  off.handle(1);\n"                                    // 4
                                                 "}\n"                                                   // 5
                                                 "TEST_CASE(\"opens once\") { run(); }\n"                // 6
                                                 "void after() {}\n"                                     // 7
                                                 "}\n");                                                 // 8
  const std::string out = outline(structure);
  EXPECT_NE(out.find("function t::MACHA_FAST_TEST(\"live_api\", test_answers_once) 2-5 in t | MACHA_FAST_TEST(\"live_api\", test_answers_once)\n"),
            std::string::npos)
      << out;
  EXPECT_NE(out.find("function t::TEST_CASE(\"opens once\") 6-6 in t | TEST_CASE(\"opens once\")\n"), std::string::npos) << out;
  EXPECT_NE(out.find("function t::after 7-7 in t"), std::string::npos) << out;
  ASSERT_EQ(structure.symbols.size(), 4u) << out;
  EXPECT_EQ(structure.symbols[1].name, "test_answers_once");
  EXPECT_EQ(structure.symbols[2].name, "opens once");
  EXPECT_NE(written_lines(structure).find("handle 4 typed Api\n"), std::string::npos) << written_lines(structure);
}

// A use says how its name was written, so that a query can tell `log.count()` on a SessionLog from
// `set.count(x)`: bare; a local or parameter of the definition it is in; through a qualifier;
// through a receiver, by the type the access reaches when the receiver is a local or parameter
// with a declared type, else by the receiver's name (`.name` when that is itself a member);
// or on an expression, which says nothing.
TEST(Lang, AUseSaysHowItWasWritten) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp,
                                                 "namespace core { char fold(char c); }\n"            // 1
                                                 "struct Files { int read(int n); };\n"               // 2
                                                 "struct Session {\n"                                 // 3
                                                 "  bool open(int peer);\n"                           // 4
                                                 "  void close();\n"                                  // 5
                                                 "  Files& _files;\n"                                 // 6
                                                 "  Session* _next;\n"                                // 7
                                                 "};\n"                                               // 8
                                                 "Session make();\n"                                  // 9
                                                 "int connect(Session& s, Session* p, int peer) {\n"  // 10
                                                 "  std::optional<Session> o;\n"                      // 11
                                                 "  auto a = make();\n"                               // 12
                                                 "  s.open(peer);\n"                                  // 13
                                                 "  p->open(peer);\n"                                 // 14
                                                 "  o->open(peer);\n"                                 // 15
                                                 "  o.reset();\n"                                     // 16
                                                 "  a.open(peer);\n"                                  // 17
                                                 "  make().open(peer);\n"                             // 18
                                                 "  s._next->close();\n"                              // 19
                                                 "  core::fold('x');\n"                               // 20
                                                 "  std::make_unique<Session>(s);\n"                  // 21
                                                 "  return retry(peer);\n"                            // 22
                                                 "}\n"                                                // 23
                                                 "void Session::close() {\n"                          // 24
                                                 "  _files.read(1);\n"                                // 25
                                                 "  this->open(2);\n"                                 // 26
                                                 "  _next->close();\n"                                // 27
                                                 "  open(3);\n"                                       // 28
                                                 "  for (const Files& f : all()) f.read(2);\n"        // 29
                                                 "  a::b::run(Point{.x = 1});\n"                      // 30
                                                 "}\n");                                              // 31
  expect_lines(written_lines(structure),
               {"Session 11 bare",
                "o 11 local",
                "s 13 local",
                "open 13 typed Session",
                "open 14 typed Session",
                "open 15 typed Session",
                "reset 16 typed std::optional",
                "open 17 member make()",
                "open 18 member make()",
                "_next 19 typed Session",
                "close 19 pointed @Session\x1f._next",
                "core 20 bare",
                "fold 20 qualified core",
                "make_unique 21 qualified std",
                "retry 22 bare",
                "peer 22 local",
                "read 25 member _files",
                "open 26 pointed this",
                "close 27 pointed _next",
                "open 28 bare",
                "read 29 typed Files",
                "run 30 qualified a::b",
                "x 30 unknown"},
               {});
}

// In a body, `T x(a);` with only names between the brackets is a variable built from them, though
// the grammar reads a function declared (Forest Quest's `game::Felled felled(land);`). `T x();`
// and a parameter written with a declarator stay declarations of functions.
TEST(Lang, AVariableBuiltFromNamesIsALocal) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp,
                                                 "void f(Land land, Sea sea) {\n"       // 1
                                                 "  game::Felled felled(land, sea);\n"  // 2
                                                 "  felled.restore(1);\n"               // 3
                                                 "  Felled none();\n"                   // 4
                                                 "  none.restore(2);\n"                 // 5
                                                 "  Felled named(Land l);\n"            // 6
                                                 "  named.restore(3);\n"                // 7
                                                 "}\n");                                // 8
  expect_lines(written_lines(structure), {"restore 3 typed game::Felled", "restore 5 member none", "restore 7 member named"}, {});
}

// A local is typed by what makes it: the smart pointer make_unique<T> and make_shared<T> return,
// the arms of a conditional when they agree, and a declarator whatever its arguments hold, the
// first of several among them (tomcully.com, Dannan, Macha).
TEST(Lang, ALocalIsTypedByWhatMakesIt) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp,
                                                 "void f(Io io, bool c, Rig rig) {\n"                                                         // 1
                                                 "  auto p = std::make_unique<game::Felled>(io);\n"                                           // 2
                                                 "  p->restore(1);\n"                                                                         // 3
                                                 "  auto s = std::make_shared<Felled>();\n"                                                   // 4
                                                 "  s->restore(2);\n"                                                                         // 5
                                                 "  Node a(io, on_still(rig.time)), b(io);\n"                                                 // 6
                                                 "  a.restore(3);\n"                                                                          // 7
                                                 "  b.restore(4);\n"                                                                          // 8
                                                 "  auto& h = c ? b : a;\n"                                                                   // 9
                                                 "  h.restore(5);\n"                                                                          // 10
                                                 "  Api off(nullptr, rig.collator, [] { return int64_t{0}; }, rig.time, \"node\", \"e\");\n"  // 11
                                                 "  off.handle(6);\n"                                                                         // 12
                                                 "  auto& m = c ? a : rig;\n"                                                                 // 13
                                                 "  m.restore(7);\n"                                                                          // 14
                                                 "}\n");                                                                                      // 15
  std::vector<std::string> lines;
  const std::string all = written_lines(structure);
  for (std::size_t at = 0, end; at < all.size(); at = end + 1) {
    end = all.find('\n', at);
    lines.emplace_back(all.substr(at, end - at));
  }
  for (const std::string wanted : {"restore 3 typed game::Felled", "restore 5 typed Felled", "restore 7 typed Node", "restore 8 typed Node",
                                   "restore 10 typed Node", "handle 12 typed Api"}) {
    EXPECT_NE(std::find(lines.begin(), lines.end(), wanted), lines.end()) << wanted << " in\n" << all;
  }
  for (const std::string& line : lines) EXPECT_FALSE(line.starts_with("restore 14 typed")) << line;
}

// The type of an element, as written: a container's first template argument, what a pointer
// points to; nothing for a map, whose elements are pairs, or a type that holds none.
TEST(Lang, TheTypeOfAnElement) {
  using core::Language;
  EXPECT_EQ(element_type(Language::cpp, "std::vector<std::unique_ptr<Felled>>"), "std::unique_ptr<Felled>");
  EXPECT_EQ(element_type(Language::cpp, "const std::span<Keeper* const>&"), "Keeper* const");
  EXPECT_EQ(element_type(Language::cpp, "std::array<Spot, 4>"), "Spot");
  EXPECT_EQ(element_type(Language::cpp, "Node**"), "Node*");
  EXPECT_EQ(element_type(Language::cpp, "std::map<int, Node>"), "");
  EXPECT_EQ(element_type(Language::cpp, "std::unordered_map<int, Node>"), "");
  EXPECT_EQ(element_type(Language::cpp, "Node"), "");
  EXPECT_EQ(element_type(Language::python, "list[Node]"), "");
}

// The type an access reaches, from a declared type as written: the type itself through `.`; through
// `->` what a pointer points to, or what a smart pointer or an optional holds. Nothing for `auto`.
TEST(Lang, TheTypeAnAccessReaches) {
  using core::Language;
  EXPECT_EQ(reached_type(Language::cpp, "Session", false), "Session");
  EXPECT_EQ(reached_type(Language::cpp, "const port::Files&", false), "port::Files");
  EXPECT_EQ(reached_type(Language::cpp, "Session*", true), "Session");
  EXPECT_EQ(reached_type(Language::cpp, "const struct node *", true), "node");
  EXPECT_EQ(reached_type(Language::cpp, "std::optional<mcp::SessionLog>", true), "mcp::SessionLog");
  EXPECT_EQ(reached_type(Language::cpp, "std::optional<mcp::SessionLog>", false), "std::optional");
  EXPECT_EQ(reached_type(Language::cpp, "std::unique_ptr<const Foo>&", true), "Foo");
  EXPECT_EQ(reached_type(Language::cpp, "std::map<std::string, std::vector<int>>", false), "std::map");
  EXPECT_EQ(reached_type(Language::cpp, "static constexpr unsigned long", false), "long");
  EXPECT_EQ(reached_type(Language::cpp, "auto", false), "");
  EXPECT_EQ(reached_type(Language::cpp, "const auto&", true), "");
  EXPECT_EQ(reached_type(Language::cpp, "decltype(x)", false), "");
  EXPECT_EQ(reached_type(Language::cpp, "Handle", true), "");                      // an overloaded ->: it does not say
  EXPECT_EQ(reached_type(Language::cpp, "std::vector<Foo>::iterator", true), "");  // nor does a nested name
  EXPECT_EQ(reached_type(Language::cpp, "", false), "");
  // A field's or a variable's declared type, from its signature.
  EXPECT_EQ(declared_type(Language::cpp, "port::Files& _files", "_files"), "port::Files&");
  EXPECT_EQ(declared_type(Language::cpp, "std::optional<mcp::SessionLog> session = {}", "session"), "std::optional<mcp::SessionLog>");
  EXPECT_EQ(declared_type(Language::cpp, "const std::set<std::string> kAdapters{\"a\"}", "kAdapters"), "const std::set<std::string>");
  EXPECT_EQ(declared_type(Language::cpp, "Session *next", "next"), "Session *");
  EXPECT_EQ(declared_type(Language::cpp, "int a[4]", "a"), "int");
  EXPECT_EQ(declared_type(Language::cpp, "int other", "missing"), "");
}

// A name written from the global scope (`::read`) is qualified by it, so that a query can tell the
// system's `read` from the method of that name it is called in.
TEST(Lang, AGlobalNameIsWrittenThroughTheGlobalScope) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp, "int Files::read(int fd) {\n  int n = ::read(fd);\n  return n + ::a::g() + read(n);\n}\n");
  expect_lines(written_lines(structure), {"read 2 qualified ::", "g 3 qualified a", "read 3 bare"}, {"read 2 bare"});
}

// The other languages say the same of a use: through `this` or `self`, a receiver, or a path.
TEST(Lang, AUseSaysHowItWasWrittenInEveryLanguage) {
  Parser parser;
  expect_lines(written_lines(parser.parse(Language::javascript, "class A {\n  m(x) {\n    this.f();\n    x.g();\n    a.b.h();\n    k();\n  }\n}\n")),
               {"f 3 member this", "g 4 member x", "h 5 member .b", "k 6 bare"}, {});
  expect_lines(written_lines(parser.parse(Language::typescript, "function m(x: T) {\n  x.g();\n  ns.f();\n}\n")), {"g 2 member x", "f 3 member ns"}, {});
  expect_lines(written_lines(parser.parse(Language::python, "class A:\n    def m(self, x):\n        self.f()\n        os.path.join(x)\n        k()\n")),
               {"f 3 member self", "join 4 member .path", "k 5 bare"}, {});
  expect_lines(written_lines(parser.parse(Language::rust,
                                          "impl S {\n  fn m(&self, x: T) {\n    self.f();\n    S::new();\n    a::b::c();\n    x.g();\n    k();\n  }\n}\n")),
               {"f 3 member self", "new 4 qualified S", "c 5 qualified a::b", "g 6 member x", "k 7 bare"}, {});
  expect_lines(written_lines(parser.parse(Language::shell, "f() {\n  g \"$1\"\n}\n")), {"g 2 bare"}, {});
}

// JavaScript: functions, classes and their members, exported bindings, and functions bound to
// names, a name qualified with dots; a signature keeps its `export`.
TEST(Lang, JavaScriptDefinitions) {
  Parser parser;
  const std::string source =
      "import { open } from \"./net.js\";\n"                // 1
      "// Dials a peer.\n"                                  // 2
      "export function dial(peer) {\n"                      // 3
      "  return open(peer);\n"                              // 4
      "}\n"                                                 // 5
      "export class Session extends Base {\n"               // 6
      "  #fd = 0;\n"                                        // 7
      "  static count = 1;\n"                               // 8
      "  constructor(fd) { super(); this.fd = fd; }\n"      // 9
      "  get size() { return 1; }\n"                        // 10
      "  async send(bytes) { await this.write(bytes); }\n"  // 11
      "}\n"                                                 // 12
      "const retry = (n) => dial(n);\n"                     // 13
      "let handler = function named() {};\n"                // 14
      "export const LIMIT = 4, other = {};\n"               // 15
      "export default function () {}\n"                     // 16
      "module.exports.run = function () {};\n"              // 17
      "obj.method = () => 1;\n"                             // 18
      "const hidden = 5;\n";                                // 19
  const core::Structure structure = parser.parse(Language::javascript, source);
  EXPECT_EQ(outline(structure),
            "function dial 3-5 | export function dial(peer)\n"
            "class Session 6-12 | export class Session extends Base\n"
            "field Session.#fd 7-7 in Session | #fd = 0\n"
            "field Session.count 8-8 in Session | static count = 1\n"
            "method Session.constructor 9-9 in Session | constructor(fd)\n"
            "method Session.size 10-10 in Session | get size()\n"
            "method Session.send 11-11 in Session | async send(bytes)\n"
            "function retry 13-13 | const retry = (n) =>\n"
            "function handler 14-14 | let handler = function named()\n"
            "constant LIMIT 15-15 | export const LIMIT = 4\n"
            "constant other 15-15 | export const other = {}\n"
            "function default 16-16 | export default function ()\n"
            "function module.exports.run 17-17 | module.exports.run = function ()\n"
            "function obj.method 18-18 | obj.method = () =>\n");
  EXPECT_EQ(doc_of(structure, "dial"), "2-2");
  expect_lines(occurrence_lines(structure),
               {"open 1 in -", "open 4 call in dial", "Base 6 in Session", "write 11 call in Session.send", "dial 13 call in retry"},
               {"dial 3 in dial", "Session 6 in Session", "retry 13 in retry"});
  EXPECT_EQ(outline(parser.parse(Language::tsx, "export function App() { return <div>{run()}</div>; }\n")), "function App 1-1 | export function App()\n");
}

// TypeScript adds interfaces, type aliases, enums, namespaces and ambient declarations.
TEST(Lang, TypeScriptDefinitions) {
  Parser parser;
  const std::string source =
      "namespace net {\n"                                                           // 1
      "  export interface Peer extends Named { host: string; connect(): void; }\n"  // 2
      "}\n"                                                                         // 3
      "type Id = string | number;\n"                                                // 4
      "enum State { Idle, Busy = 2 }\n"                                             // 5
      "abstract class Pool<T> implements Closeable {\n"                             // 6
      "  private items: T[] = [];\n"                                                // 7
      "  abstract take(): T;\n"                                                     // 8
      "  give(item: T): void { this.items.push(item); }\n"                          // 9
      "}\n"                                                                         // 10
      "export function make<T>(n: number): Pool<T> { return new Pool<T>(); }\n"     // 11
      "declare function ext(x: number): string;\n"                                  // 12
      "export const enum Flag { A }\n"                                              // 13
      "declare module \"lib\" { export function f(): void; }\n";                    // 14
  const core::Structure structure = parser.parse(Language::typescript, source);
  EXPECT_EQ(outline(structure),
            "namespace net 1-3 | namespace net\n"
            "interface net.Peer 2-2 in net | export interface Peer extends Named\n"
            "field net.Peer.host 2-2 in net.Peer | host: string\n"
            "method net.Peer.connect 2-2 in net.Peer | connect(): void\n"
            "alias Id 4-4 | type Id = string | number\n"
            "enum State 5-5 | enum State\n"
            "constant State.Idle 5-5 in State | Idle\n"
            "constant State.Busy 5-5 in State | Busy = 2\n"
            "class Pool 6-10 | abstract class Pool<T> implements Closeable\n"
            "field Pool.items 7-7 in Pool | private items: T[] = []\n"
            "method Pool.take 8-8 in Pool | abstract take(): T\n"
            "method Pool.give 9-9 in Pool | give(item: T): void\n"
            "function make 11-11 | export function make<T>(n: number): Pool<T>\n"
            "function ext 12-12 | declare function ext(x: number): string\n"
            "enum Flag 13-13 | export const enum Flag\n"
            "constant Flag.A 13-13 in Flag | A\n"
            "module lib 14-14 | declare module \"lib\"\n"
            "function lib.f 14-14 in lib | export function f(): void\n");
  expect_lines(occurrence_lines(structure), {"Named 2 in net.Peer", "push 9 call in Pool.give", "Pool 11 call in make", "Closeable 6 in Pool"},
               {"Pool 6 in Pool", "make 11 in make"});
}

// Rust: modules, types, traits, impl blocks and their methods, constants, statics, aliases and
// `macro_rules!`; a span starts at its attributes, and the doc comment is above them.
TEST(Lang, RustDefinitions) {
  Parser parser;
  const std::string source =
      "use std::io;\n"                                                         // 1
      "mod net {\n"                                                            // 2
      "    /// A session.\n"                                                   // 3
      "    #[derive(Debug)]\n"                                                 // 4
      "    pub struct Session { fd: i32 }\n"                                   // 5
      "    pub enum State { Idle, Busy(u8) }\n"                                // 6
      "    pub trait Open { fn open(&self) -> bool; }\n"                       // 7
      "    impl Open for Session {\n"                                          // 8
      "        fn open(&self) -> bool { self.check(); helper(1) }\n"           // 9
      "    }\n"                                                                // 10
      "    impl Session { pub fn new(fd: i32) -> Self { Session { fd } } }\n"  // 11
      "}\n"                                                                    // 12
      "const LIMIT: u32 = 4;\n"                                                // 13
      "static mut COUNT: u32 = 0;\n"                                           // 14
      "type Id = u64;\n"                                                       // 15
      "macro_rules! square { ($x:expr) => { $x * $x }; }\n"                    // 16
      "pub fn run<T: Open>(t: &T) -> bool { t.open() && net::helper(2) }\n"    // 17
      "union Bits { i: u32, f: f32 }\n"                                        // 18
      "mod tests;\n";                                                          // 19
  const core::Structure structure = parser.parse(Language::rust, source);
  EXPECT_EQ(outline(structure),
            "module net 2-12 | mod net\n"
            "struct net::Session 4-5 in net | pub struct Session\n"
            "field net::Session::fd 5-5 in net::Session | fd: i32\n"
            "enum net::State 6-6 in net | pub enum State\n"
            "constant net::State::Idle 6-6 in net::State | Idle\n"
            "constant net::State::Busy 6-6 in net::State | Busy(u8)\n"
            "trait net::Open 7-7 in net | pub trait Open\n"
            "method net::Open::open 7-7 in net::Open | fn open(&self) -> bool\n"
            "impl net::Session 8-10 in net | impl Open for Session\n"
            "method net::Session::open 9-9 in net::Session | fn open(&self) -> bool\n"
            "impl net::Session 11-11 in net | impl Session\n"
            "method net::Session::new 11-11 in net::Session | pub fn new(fd: i32) -> Self\n"
            "constant LIMIT 13-13 | const LIMIT: u32 = 4\n"
            "variable COUNT 14-14 | static mut COUNT: u32 = 0\n"
            "alias Id 15-15 | type Id = u64\n"
            "macro square 16-16 | macro_rules! square\n"
            "function run 17-17 | pub fn run<T: Open>(t: &T) -> bool\n"
            "union Bits 18-18 | union Bits\n"
            "field Bits::i 18-18 in Bits | i: u32\n"
            "field Bits::f 18-18 in Bits | f: f32\n"
            "module tests 19-19 | mod tests\n");
  EXPECT_EQ(doc_of(structure, "net::Session"), "3-3");
  expect_lines(occurrence_lines(structure),
               {"check 9 call in net::Session::open", "helper 9 call in net::Session::open", "open 17 call in run", "helper 17 call in run",
                "Open 8 in net::Session", "Debug 4 in net::Session"},
               {"run 17 in run", "Bits 18 in Bits"});
}

// Python: classes, functions, methods and module-level assignments; a decorated definition starts
// at its decorators, which its signature keeps.
TEST(Lang, PythonDefinitions) {
  Parser parser;
  const std::string source =
      "import os\n"                               // 1
      "from net import open as op\n"              // 2
      "LIMIT = 4\n"                               // 3
      "x, y = 1, 2\n"                             // 4
      "# A session.\n"                            // 5
      "class Session(Base, metaclass=Meta):\n"    // 6
      "    \"\"\"Doc.\"\"\"\n"                    // 7
      "    count = 0\n"                           // 8
      "    def __init__(self, fd):\n"             // 9
      "        self.fd = fd\n"                    // 10
      "    @property\n"                           // 11
      "    def size(self):\n"                     // 12
      "        return helper(self.fd).total()\n"  // 13
      "async def dial(peer: str) -> bool:\n"      // 14
      "    def inner():\n"                        // 15
      "        pass\n"                            // 16
      "    return await op(peer)\n"               // 17
      "@decorate(1)\n"                            // 18
      "def wrapped():\n"                          // 19
      "    pass\n"                                // 20
      "if __name__ == \"__main__\":\n"            // 21
      "    main()\n";                             // 22
  const core::Structure structure = parser.parse(Language::python, source);
  EXPECT_EQ(outline(structure),
            "variable LIMIT 3-3 | LIMIT = 4\n"
            "variable x 4-4 | x, y = 1, 2\n"
            "variable y 4-4 | x, y = 1, 2\n"
            "class Session 6-13 | class Session(Base, metaclass=Meta)\n"
            "field Session.count 8-8 in Session | count = 0\n"
            "method Session.__init__ 9-10 in Session | def __init__(self, fd)\n"
            "method Session.size 11-13 in Session | @property def size(self)\n"
            "function dial 14-17 | async def dial(peer: str) -> bool\n"
            "function wrapped 18-20 | @decorate(1) def wrapped()\n");
  EXPECT_EQ(doc_of(structure, "Session"), "5-5");
  expect_lines(occurrence_lines(structure),
               {"helper 13 call in Session.size", "total 13 call in Session.size", "op 17 call in dial", "main 22 call in -", "Base 6 in Session",
                "property 11 in Session.size"},
               {"x 4 in x", "x 4 in y", "y 4 in y", "dial 14 in dial", "Session 6 in Session"});
}

// Shell: functions, aliases, and variables assigned or declared at the top level; every command
// a script runs is a call. A `#!` line is not a doc comment.
TEST(Lang, ShellDefinitions) {
  Parser parser;
  const std::string source =
      "#!/bin/bash\n"                      // 1
      "# Says hello.\n"                    // 2
      "greet() {\n"                        // 3
      "  echo \"hi $1\"\n"                 // 4
      "}\n"                                // 5
      "function build {\n"                 // 6
      "  greet world\n"                    // 7
      "  make -j4\n"                       // 8
      "}\n"                                // 9
      "alias ll='ls -l'\n"                 // 10
      "export PATH=\"$HOME/bin:$PATH\"\n"  // 11
      "LIMIT=4\n"                          // 12
      "readonly NAME=x\n"                  // 13
      "source ./lib.sh\n"                  // 14
      "build\n";                           // 15
  const core::Structure structure = parser.parse(Language::shell, source);
  EXPECT_EQ(outline(structure),
            "function greet 3-5 | greet()\n"
            "function build 6-9 | function build\n"
            "alias ll 10-10 | alias ll='ls -l'\n"
            "variable PATH 11-11 | export PATH=\"$HOME/bin:$PATH\"\n"
            "variable LIMIT 12-12 | LIMIT=4\n"
            "constant NAME 13-13 | readonly NAME=x\n");
  EXPECT_EQ(doc_of(structure, "greet"), "2-2");
  expect_lines(occurrence_lines(structure),
               {"echo 4 call in greet", "greet 7 call in build", "make 8 call in build", "build 15 call in -", "HOME 11 in PATH", "source 14 call in -"},
               {"greet 3 in greet", "build 6 in build", "world 7 in build"});
}

TEST(Lang, NoGrammarGivesNoStructure) {
  Parser parser;
  EXPECT_TRUE(parser.parse(Language::none, "int f() {}\n").symbols.empty());
  EXPECT_TRUE(parser.parse(Language::yaml, "# Title\na: 1\n").symbols.empty());
  EXPECT_TRUE(parser.parse(Language::c, "").symbols.empty());
}

// Nesting is bounded: a pathological file is parsed as far as the bound, not to a crash.
TEST(Lang, DeepNestingIsBounded) {
  Parser parser;
  std::string source;
  for (int i = 0; i < 5000; ++i) source += "namespace n" + std::to_string(i) + " {\n";
  source += "int deep;\n";
  for (int i = 0; i < 5000; ++i) source += "}\n";
  const core::Structure structure = parser.parse(Language::cpp, source);
  EXPECT_FALSE(structure.symbols.empty());
  EXPECT_LE(structure.symbols.size(), 300u);
}

// Markdown: ATX and setext headings, nested by level; a section runs to the next heading of its
// level or higher, less trailing blank lines. Front matter and fenced code hold no headings.
TEST(Lang, MarkdownHeadings) {
  Parser parser;
  const std::string source =
      "---\n"              // 1
      "title: x\n"         // 2
      "---\n"              // 3
      "# Argus\n"          // 4
      "\n"                 // 5
      "Intro.\n"           // 6
      "\n"                 // 7
      "## Build\n"         // 8
      "\n"                 // 9
      "```sh\n"            // 10
      "# not a heading\n"  // 11
      "```\n"              // 12
      "\n"                 // 13
      "Setext heading\n"   // 14
      "--------------\n"   // 15
      "text\n"             // 16
      "  ### Deep ###\n"   // 17
      "# Second `one`\n"   // 18
      "\n";                // 19
  EXPECT_EQ(outline(parser.parse(Language::markdown, source)),
            "heading Argus 4-17 | # Argus\n"
            "heading Build 8-12 in Argus | ## Build\n"
            "heading Setext heading 14-17 in Argus | ## Setext heading\n"
            "heading Deep 17-17 in Setext heading | ### Deep\n"
            "heading Second `one` 18-18 | # Second `one`\n");
}

TEST(Lang, MarkdownWhatIsNotAHeading) {
  Parser parser;
  const std::string source =
      "#hashtag\n"             // 1
      "    # indented code\n"  // 2
      "####### seven\n"        // 3
      "#\n"                    // 4: empty, left out
      "- item\n"               // 5
      "---\n"                  // 6: a break after a list item
      "~~~~\n"                 // 7
      "# in fence\n"           // 8
      "~~~\n"                  // 9: too short to close it
      "# still in fence\n"     // 10
      "~~~~~\n"                // 11
      "Para\n"                 // 12
      "===\n"                  // 13
      "```\n"                  // 14: never closed
      "# code to the end\n";   // 15
  EXPECT_EQ(outline(parser.parse(Language::markdown, source)), "heading Para 12-15 | # Para\n");
}

// CMake: functions and macros to their end, the targets, and the options. Comments, quoted and
// bracket arguments hide what they hold.
TEST(Lang, CMakeDefinitions) {
  Parser parser;
  const std::string source =
      "cmake_minimum_required(VERSION 3.25)\n"                 // 1
      "project(Argus VERSION 0.1.0 LANGUAGES C CXX)\n"         // 2
      "option(ARGUS_BUILD_TESTING \"Build the tests\" OFF)\n"  // 3
      "# add_library(commented_out)\n"                         // 4
      "FUNCTION(argus_warnings target)\n"                      // 5
      "  add_library(warned INTERFACE)\n"                      // 6
      "  add_library(${target}_x INTERFACE)\n"                 // 7: a name not known until run
      "endfunction()\n"                                        // 8
      "macro(helper)\n"                                        // 9
      "endmacro()\n"                                           // 10
      "add_library(argus_lib STATIC\n"                         // 11
      "  a.cpp \"b (x).cpp\"\n"                                // 12
      "  [[c.cpp )]])\n"                                       // 13
      "add_executable(argus tools/argus.cpp)\n"                // 14
      "if(ARGUS_BUILD_TESTING)\n"                              // 15
      "  add_executable (argus_tests t.cpp)\n"                 // 16
      "endif()\n"                                              // 17
      "#[[ add_executable(in_bracket_comment) ]]\n"            // 18
      "set(x \"a ) in a string\" # a comment )\n"              // 19
      "  y)\n"                                                 // 20
      "add_custom_target(bench COMMAND x)\n";                  // 21
  EXPECT_EQ(outline(parser.parse(Language::cmake, source)),
            "variable ARGUS_BUILD_TESTING 3-3 | option(ARGUS_BUILD_TESTING \"Build the tests\" OFF)\n"
            "function argus_warnings 5-8 | function(argus_warnings target)\n"
            "target warned 6-6 in argus_warnings | add_library(warned INTERFACE)\n"
            "macro helper 9-10 | macro(helper)\n"
            "target argus_lib 11-13 | add_library(argus_lib STATIC)\n"
            "target argus 14-14 | add_executable(argus)\n"
            "target argus_tests 16-16 | add_executable(argus_tests)\n"
            "target bench 21-21 | add_custom_target(bench)\n");
}

TEST(Lang, CMakeBrokenFiles) {
  Parser parser;
  // An unclosed function runs to the end; an unclosed command is not read.
  EXPECT_EQ(outline(parser.parse(Language::cmake, "function(f)\n  add_library(t)\n  add_library(u\n")),
            "function f 1-3 | function(f)\n"
            "target t 2-2 in f | add_library(t)\n");
  EXPECT_EQ(outline(parser.parse(Language::cmake, "endfunction()\nadd_library(\"\n")), "");
  EXPECT_EQ(outline(parser.parse(Language::cmake, "#[==[ open\nadd_library(x)\n")), "");
}

// The fuzz target's probe holds on the edges a fuzzer finds first.
TEST(Lang, OutlineProbeHolds) {
  for (const std::string& input :
       {std::string(), std::string("#"), std::string("# a\n## b\n# c"), std::string("a\n=\n-\n"), std::string("```\n"), std::string("---\n"),
        std::string("function(\n"), std::string("endmacro()endfunction()"), std::string("macro(m)function(f)add_library(x)"), std::string("#[[\n"),
        std::string("[[x]]add_library([==[a]==] b)"), std::string("\"\\"), std::string("x(\"\\\n\")"), std::string("\xff\xfe# \xff\n=\n", 9),
        std::string(300, '#') + " x\n", std::string(5000, '(')}) {
    probe_outlines(input);
  }
  std::string deep;
  for (int k = 0; k < 1000; ++k) deep += "function(f" + std::to_string(k) + ")\n";
  EXPECT_EQ(probe_outlines(deep), max_nesting);
}

// Each relation as "line kind target", and the qualified name of the type it is from.
std::string relations(const core::Structure& structure) {
  static constexpr const char* kKinds[] = {"include", "import", "base", "implements", "exports"};
  std::string out;
  for (const core::Relation& r : structure.relations) {
    out += std::to_string(r.line) + " " + kKinds[static_cast<int>(r.kind)] + " " + r.target;
    if (r.from >= 0) out += " from " + structure.symbols[static_cast<std::size_t>(r.from)].qualified;
    out += "\n";
  }
  return out;
}

// A module may export a declaration by a statement of its own, apart from the declaration: each
// local name so exported is recorded. A re-export from another module names nothing of this one.
TEST(Lang, ANameExportedByItsOwnStatementIsRecorded) {
  Parser parser;
  const std::string ts =
      "class Scene {}\n"                      // 1
      "function make() {}\n"                  // 2
      "const limit = 4\n"                     // 3
      "class Hidden {}\n"                     // 4
      "export default Scene\n"                // 5
      "export { make, limit as LIMIT }\n"     // 6
      "export { other } from \"./other\"\n";  // 7
  EXPECT_EQ(relations(parser.parse(core::Language::typescript, ts)),
            "5 exports Scene\n"
            "6 exports make\n"
            "6 exports limit\n"
            "7 import ./other\n");
  EXPECT_EQ(relations(parser.parse(core::Language::javascript, "class A {}\nexport default A;\n")), "2 exports A\n");
}

// An export macro between `class` and the name is not the name: the type keeps its name, bases and
// members.
TEST(Lang, AnExportMacroIsNotTheTypesName) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp,
                                                 "namespace d {\n"                                          // 1
                                                 "class DAGDA_EXPORT Node : public Base {\n"                // 2
                                                 " public:\n"                                               // 3
                                                 "  void open();\n"                                         // 4
                                                 "};\n"                                                     // 5
                                                 "struct DANNAN_API Plan {\n"                               // 6
                                                 "  int steps;\n"                                           // 7
                                                 "};\n"                                                     // 8
                                                 "class __attribute__((visibility(\"default\"))) Wide {\n"  // 9
                                                 "  void go();\n"                                           // 10
                                                 "};\n"                                                     // 11
                                                 "}\n");                                                    // 12
  const std::string out = outline(structure);
  expect_lines(out,
               {"class d::Node 2-5 in d | class DAGDA_EXPORT Node : public Base", "method d::Node::open 4-4 in d::Node | void open()",
                "struct d::Plan 6-8 in d | struct DANNAN_API Plan", "field d::Plan::steps 7-7 in d::Plan | int steps",
                "method d::Wide::go 10-10 in d::Wide | void go()"},
               {});
  EXPECT_EQ(out.find("d::DAGDA_EXPORT"), std::string::npos) << out;
  EXPECT_EQ(out.find("d::DANNAN_API"), std::string::npos) << out;
  EXPECT_NE(relations(structure).find("2 base Base from d::Node\n"), std::string::npos) << relations(structure);
}

// A call-shaped macro after a declarator annotates it: the member keeps its name, and the macro is
// neither a definition nor a call; it is left out with its arguments, which grep still finds.
TEST(Lang, AnAnnotationMacroIsNotADefinitionOrACall) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp,
                                                 "class Store {\n"                                           // 1
                                                 "  void put() DANNAN_REQUIRES(_mutex);\n"                   // 2
                                                 "  void get() const DANNAN_EXCLUDES(_mutex);\n"             // 3
                                                 "  Mutex _mutex;\n"                                         // 4
                                                 "  std::map<int, int> _slots DANNAN_GUARDED_BY(_mutex);\n"  // 5
                                                 "  int _count GUARDED_BY(_mutex) = 0;\n"                    // 6
                                                 "};\n");                                                    // 7
  const std::string out = outline(structure);
  expect_lines(out,
               {"field Store::_slots 5-5 in Store | std::map<int, int> _slots DANNAN_GUARDED_BY(_mutex)",
                "field Store::_count 6-6 in Store | int _count GUARDED_BY(_mutex) = 0"},
               {});
  EXPECT_EQ(out.find("GUARDED_BY 5"), std::string::npos) << out;
  EXPECT_EQ(out.find("Store::DANNAN_GUARDED_BY"), std::string::npos) << out;
  EXPECT_EQ(out.find("Store::GUARDED_BY"), std::string::npos) << out;
  EXPECT_NE(out.find("method Store::put 2-2"), std::string::npos) << out;
  EXPECT_NE(out.find("method Store::get 3-3"), std::string::npos) << out;
  const std::string uses = occurrence_lines(structure);
  for (const char* macro : {"DANNAN_REQUIRES", "DANNAN_EXCLUDES", "DANNAN_GUARDED_BY", "GUARDED_BY"}) {
    EXPECT_EQ(uses.find(std::string(macro) + " "), std::string::npos) << macro << " in\n" << uses;
  }
  EXPECT_NE(uses.find("std 5 in Store::_slots\n"), std::string::npos) << uses;
}

// An annotated lambda (`[&](int n) REQUIRES(m) -> int {`) inside a function leaves the function's
// span whole, so what follows the lambda is still the function's (Dagda's run_write).
TEST(Lang, AnAnnotatedLambdaKeepsItsFunctionWhole) {
  Parser parser;
  const core::Structure structure = parser.parse(Language::cpp,
                                                 "int run(int x) {\n"                                          // 1
                                                 "  const auto on = [&](int n) DANNAN_REQUIRES(m) -> int {\n"  // 2
                                                 "    return n;\n"                                             // 3
                                                 "  };\n"                                                      // 4
                                                 "  const auto off = [&]() mutable ARGUS_EXCLUDES(m) { };\n"   // 5
                                                 "  note(x);\n"                                                // 6
                                                 "  return on(x);\n"                                           // 7
                                                 "}\n");                                                       // 8
  expect_lines(outline(structure), {"function run 1-8 | int run(int x)"}, {});
  expect_lines(occurrence_lines(structure), {"note 6 call in run"}, {"DANNAN_REQUIRES 2 call in run", "ARGUS_EXCLUDES 5 call in run"});
}

// Includes as written, without their quotes or brackets, wherever the preprocessor allows them at
// file scope; each base of a named class or struct, without its template arguments.
TEST(Lang, CFamilyRelations) {
  Parser parser;
  const std::string source =
      "#include \"net/session.h\"\n"
      "#include <vector>\n"
      "#ifdef X\n"
      "#include \"x.h\"\n"
      "#endif\n"
      "namespace net {\n"
      "class Dialer : public Session, private std::vector<int>, Base<T>::Inner {\n"
      "  struct Item : Node {};\n"
      "};\n"
      "struct : Hidden {} unnamed;\n"
      "}  // namespace net\n";
  EXPECT_EQ(relations(parser.parse(core::Language::cpp, source)),
            "1 include net/session.h\n"
            "2 include vector\n"
            "4 include x.h\n"
            "7 base Session from net::Dialer\n"
            "7 base std::vector from net::Dialer\n"
            "7 base Base<T>::Inner from net::Dialer\n"
            "8 base Node from net::Dialer::Item\n");
  EXPECT_EQ(relations(parser.parse(core::Language::c, "#include <stdio.h>\n#include \"a.h\"\n")), "1 include stdio.h\n2 include a.h\n");
}

// Each module imported or re-exported, as written without its quotes, and a CommonJS `require`
// of a literal at the top level; each named base of a class or interface, and each interface a
// class implements, without type arguments. A computed base names nothing.
TEST(Lang, ScriptRelations) {
  Parser parser;
  const std::string js =
      "import x from \"./a.js\";\n"
      "import 'side';\n"
      "export { y } from './b';\n"
      "export * from \"c\";\n"
      "const fs = require(\"fs\"), path = require(name);\n"
      "class Dialer extends net.Base {}\n"
      "class Other extends mixin(A) {}\n"
      "const { join } = require('path');\n";
  EXPECT_EQ(relations(parser.parse(core::Language::javascript, js)),
            "1 import ./a.js\n"
            "2 import side\n"
            "3 import ./b\n"
            "4 import c\n"
            "5 import fs\n"
            "6 base net.Base from Dialer\n"
            "8 import path\n");
  const std::string ts =
      "import type { T } from \"./types\";\n"
      "import fs = require(\"fs\");\n"
      "export class Dialer extends Base<T> implements Session, ns.Closer<X> {}\n"
      "interface Item extends Node, Other<Y> {}\n";
  EXPECT_EQ(relations(parser.parse(core::Language::typescript, ts)),
            "1 import ./types\n"
            "2 import fs\n"
            "3 base Base from Dialer\n"
            "3 implements Session from Dialer\n"
            "3 implements ns.Closer from Dialer\n"
            "4 base Node from Item\n"
            "4 base Other from Item\n");
}

// Each path a `use` brings in, in full: a list is expanded, an alias is dropped, `self` names the
// list's own path and a glob names its module. A `mod` without a body includes that module's file;
// `impl Trait for Type` is an edge from the impl to the trait, without its type arguments.
TEST(Lang, RustRelations) {
  Parser parser;
  const std::string source =
      "use std::collections::HashMap;\n"
      "use crate::net::{self, Session, io::Read as R};\n"
      "use super::*;\n"
      "pub use a::b::c as d;\n"
      "mod net;\n"
      "mod inline { use x::y; }\n"
      "impl fmt::Display for Dialer {}\n"
      "impl<T> From<T> for Wrapper<T> {}\n"
      "impl Dialer {}\n";
  EXPECT_EQ(relations(parser.parse(core::Language::rust, source)),
            "1 import std::collections::HashMap\n"
            "2 import crate::net\n"
            "2 import crate::net::Session\n"
            "2 import crate::net::io::Read\n"
            "3 import super\n"
            "4 import a::b::c\n"
            "5 include net\n"
            "6 import x::y\n"
            "7 implements fmt::Display from Dialer\n"
            "8 implements From from Wrapper\n");
}

// Each module imported, wherever the import is (a lazy import in a function, a guarded one in a
// `try`), and for `from` the module, relative dots and all; `__future__` is not a module. Each
// base of a class as written, a subscripted one by what it subscripts; keywords are not bases.
TEST(Lang, PythonRelations) {
  Parser parser;
  const std::string source =
      "import os\n"
      "import a.b, c as d\n"
      "from .x import y, z\n"
      "from .. import w\n"
      "from __future__ import annotations\n"
      "try:\n"
      "    import json\n"
      "except ImportError:\n"
      "    json = None\n"
      "def f():\n"
      "    import lazy\n"
      "class Dialer(Base, net.Session, Generic[T], metaclass=Meta):\n"
      "    class Item(Node): pass\n";
  EXPECT_EQ(relations(parser.parse(core::Language::python, source)),
            "1 import os\n"
            "2 import a.b\n"
            "2 import c\n"
            "3 import .x\n"
            "4 import ..\n"
            "7 import json\n"
            "11 import lazy\n"
            "12 base Base from Dialer\n"
            "12 base net.Session from Dialer\n"
            "12 base Generic from Dialer\n"
            "13 base Node from Dialer.Item\n");
}

// `source` and `.` include the file they name, wherever they run (a branch, a function, a list),
// as written without its quotes; expansions are kept. A `source` that is only an argument, or that
// names nothing, is not one.
TEST(Lang, ShellRelations) {
  Parser parser;
  const std::string source =
      "source lib/common.sh\n"
      ". \"$DIR/env.sh\"\n"
      "if [ -f ~/.local ]; then\n"
      "  . ~/.local\n"
      "fi\n"
      "load() { source 'plugins.zsh'; }\n"
      "[ -r x.sh ] && . x.sh\n"
      "echo source not.sh\n"
      "source\n";
  EXPECT_EQ(relations(parser.parse(core::Language::shell, source)),
            "1 include lib/common.sh\n"
            "2 include $DIR/env.sh\n"
            "4 include ~/.local\n"
            "6 include plugins.zsh\n"
            "7 include x.sh\n");
}

// Found by fuzz_structure on Linux: two bytes, "<<", gave an occurrence outside the file or with
// no name. Every occurrence is on a line of the file and names something.
TEST(Lang, AnOccurrenceIsOnALineAndNamed) {
  Parser parser;
  for (const core::Language language : {core::Language::c, core::Language::cpp, core::Language::javascript, core::Language::typescript, core::Language::tsx,
                                        core::Language::rust, core::Language::python, core::Language::shell}) {
    for (const std::string_view input : {std::string_view("<<"), std::string_view("<<\n"), std::string_view("cat <<"), std::string_view("x <<EOF")}) {
      for (const core::Occurrence& o : parser.parse(language, input).occurrences) {
        EXPECT_EQ(o.line, 1u) << core::language_name(language) << " on \"" << input << "\": " << o.name;
        EXPECT_FALSE(o.name.empty()) << core::language_name(language) << " on \"" << input << "\" at line " << o.line;
      }
    }
  }
}

// The structure probe holds for every grammar on broken, empty and hostile input, and counts what
// it finds on code that reads.
TEST(Lang, StructureProbeHolds) {
  Parser parser;
  for (const std::string& input : {std::string(),
                                   std::string("\n"),
                                   std::string("{"),
                                   std::string("}}}"),
                                   std::string("class"),
                                   std::string("fn f("),
                                   std::string("def f(:\n  x"),
                                   std::string("@d\n"),
                                   std::string("f() {"),
                                   std::string("alias ="),
                                   std::string("export default"),
                                   std::string("impl<T> for {"),
                                   std::string("template <class T> template <class U>"),
                                   std::string("\xff\xfe\x00x", 4),
                                   std::string(5000, '{'),
                                   std::string(5000, '('),
                                   std::string("macro_rules! ") + std::string(5000, 'm') + " {}",
                                   std::string("int ") + std::string(5000, 'x') + "(void) {}",
                                   std::string("<<"),
                                   std::string("#include"),
                                   std::string("#include \"\""),
                                   std::string("import"),
                                   std::string("from . import"),
                                   std::string("class A(:"),
                                   std::string("class A extends"),
                                   std::string("source"),
                                   std::string(". ''"),
                                   std::string("use a::{"),
                                   std::string("use ") + [] {
                                     std::string nested;
                                     for (int i = 0; i < 2000; ++i) nested += "a::{";
                                     return nested;
                                   }()}) {
    probe_structure(parser, input);
  }
  EXPECT_GT(probe_structure(parser, "int f(void) { return g(); }\nclass A { void m(); };\n"), 0u);
  EXPECT_GT(probe_structure(parser, "def f():\n    return g()\n"), 0u);
}

// What the walks give for one file of each language is pinned to the structure version, which a
// store keeps in its manifest: a store built by another walk is built again. A failure here means a
// walk changed; raise `core::structure_version` and pin the new hash beside it.
TEST(Lang, TheStructureVersionPinsTheWalks) {
  Parser parser;
  const std::pair<Language, std::string> samples[] = {
      {Language::c, "#include \"a.h\"\n/** Doc. */\nstruct s { int x; };\nstatic int f(int a) { return g(a); }\n"},
      {Language::cpp,
       "#include <vector>\nnamespace n {\ntemplate <class T> class A : public B<T>, C {\n public:\n  A();\n  int m() const { return k(x) + ::h(); }\n};\n"
       "TEST(S, T) { EXPECT_EQ(f(), 1); }\nclass N_API D { int _v N_GUARDED_BY(_m); void p() N_REQUIRES(_m); };\nint q() { auto l = [&]() N_REQUIRES(_m) -> "
       "int { return 1; }; return l(); }\nvoid w(void (*cb)(), Fn done) { cb(); done(); }\n"
       "void z(P p) { auto s = p.q(); s->r[0].t(); [h = s] { h->u(); }; }\n}  // namespace n\n"},
      {Language::javascript, "import x from './x.js';\nconst y = require('y');\nexport class A extends x.B { m() { return f(); } }\nfunction g() {}\n"},
      {Language::typescript,
       "import type { T } from '../t';\nexport interface I extends J<T> { a: number }\nexport class C implements I { a = 1; }\ntype U = T | I;\n"
       "function h(cb: () => void) { cb(); return new Promise((r) => { const k = () => r(1); k(); }); }\n"},
      {Language::tsx, "import React from 'react';\nexport function V(): JSX.Element { return <div>{f()}</div>; }\n"},
      {Language::typescript, "class A {}\nconst b = 1\nexport default A\nexport { b as c }\n"},
      {Language::rust, "use std::{fmt, io::Read as R};\nmod net;\n/// Doc.\npub struct S { x: u8 }\nimpl fmt::Display for S {\n  fn fmt(&self) { g(); }\n}\n"},
      {Language::python, "import os, a.b as c\nfrom . import d\nclass K(Base, m.Mixin):\n    \"\"\"Doc.\"\"\"\n    def f(self):\n        return g()\n"},
      {Language::shell, "#!/bin/sh\n. \"$HERE/lib.sh\"\nsource ./more.sh\nf() { g \"$1\"; }\nX=1\n"},
      {Language::markdown, "# A\ntext\n## B\n```\n# not\n```\nC\n=\n"},
      {Language::cmake, "function(f a)\nendfunction()\nadd_library(l x.cpp)\ntarget_link_libraries(l\n  PRIVATE m)\noption(O \"o\" ON)\n"},
  };
  std::string all;
  for (const auto& [language, source] : samples) {
    const core::Structure s = parser.parse(language, source);
    all += outline(s) + occurrence_lines(s) + written_lines(s) + relations(s);
    for (const core::Symbol& symbol : s.symbols) all += std::to_string(symbol.doc.first_line) + "-" + std::to_string(symbol.doc.last_line) + "\n";
    // Every field a walk writes, so that a change to how a use was written is caught too.
    for (const core::Occurrence& o : s.occurrences) {
      all += o.name + " " + std::to_string(o.line) + " " + std::to_string(static_cast<int>(o.form)) + " " + o.via + " " + std::to_string(o.enclosing) + " " +
             std::to_string(static_cast<int>(o.role)) + "\n";
    }
    for (const core::Symbol& symbol : s.symbols)
      all += symbol.signature + " " + std::to_string(static_cast<int>(symbol.kind)) + " " + std::to_string(symbol.parent) + "\n";
  }
  EXPECT_EQ(std::make_pair(core::structure_version, core::content_hash(all)), std::make_pair(std::uint32_t{7}, std::uint64_t{7226541416522068448u})) << all;
}

}  // namespace
}  // namespace argus::lang

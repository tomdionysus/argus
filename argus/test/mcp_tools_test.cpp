//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include "argus/index/indexer.h"
#include "argus/lang/parser.h"
#include "argus/mcp/call_log.h"
#include "argus/mcp/tools.h"
#include "argus/query/brief.h"
#include "argus/query/find.h"
#include "argus/query/grep.h"
#include "argus/query/map.h"
#include "argus/query/refs.h"
#include "argus/query/show.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::mcp {
namespace {

const std::string kRoot = "/w/r";
const std::string kOther = "/w/o";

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
  // Another tree, which a call names by `root`.
  store::Store other_store{files, "/cache/argus/o", kOther};
  index::Indexer other_indexer{files,
                               file_set,
                               other_store,
                               executor,
                               [this](std::size_t, core::Language l, std::string_view s) { return parser.parse(l, s); },
                               port::Logger(log, "index")};
  int refreshes = 0;
  std::string stale;
  bool unavailable = false;
  std::vector<std::string> roots_asked;
  // The session runs in net/, as Claude does in a subdirectory of the project.
  Tools tools{files, kRoot + "/net", [this](std::string_view root, std::string& error) -> std::optional<Indexed> {
                ++refreshes;
                roots_asked.emplace_back(root);
                if (unavailable) {
                  error = "HOME is not set, so there is nowhere to keep the index";
                  return std::nullopt;
                }
                if (root == "/w/o" || root == "other") {
                  const auto report = other_indexer.refresh(kOther, {});
                  EXPECT_TRUE(report.ok) << report.error;
                  return Indexed{kOther, other_store.snapshot(), "", "main 1234567", false};
                }
                if (!root.empty()) {
                  error = std::string(root) + " is outside the session's root";
                  return std::nullopt;
                }
                const auto report = indexer.refresh(kRoot, {});
                EXPECT_TRUE(report.ok) << report.error;
                return Indexed{kRoot, store.snapshot(), stale};
              }};

  World() {
    files.put(kRoot + "/net/session.h",
              "#pragma once\n"
              "namespace net {\n"
              "// One peer's connection.\n"
              "class Session {\n"
              " public:\n"
              "  bool open(const char* peer);\n"
              "};\n"
              "}  // namespace net\n");
    files.put(kRoot + "/net/dialer.cpp",
              "#include \"session.h\"\n"
              "namespace net {\n"
              "bool connect(Session& session) {\n"
              "  return session.open(\"a\");\n"
              "}\n"
              "}  // namespace net\n");
    files.put(kRoot + "/app/main.py", "import os\n\ndef main():\n    return os.getcwd()\n");
    files.put(kOther + "/lib/pool.h", "#pragma once\nnamespace pool {\n// Workers.\nclass Pool {\n public:\n  bool open(int n);\n};\n}  // namespace pool\n");
    files.put(kOther + "/lib/use.cpp", "#include \"pool.h\"\nbool start(pool::Pool& p) {\n  return p.open(4);\n}\n");
  }

  const store::Snapshot& other_snapshot() {
    other_indexer.refresh(kOther, {});
    return *other_store.snapshot();
  }

  const store::Snapshot& snapshot() {
    indexer.refresh(kRoot, {});
    return *store.snapshot();
  }

  ToolResult answer(const std::string& tool, std::string_view arguments) {
    std::string error;
    const auto parsed = parse_json(arguments, error);
    EXPECT_TRUE(parsed) << error;
    ToolCall call = tools.call(tool, parsed ? *parsed : Json::object());
    EXPECT_TRUE(call.result) << tool << " " << arguments << ": " << call.refused;
    return call.result.value_or(ToolResult{"", true});
  }

  std::string refused(const std::string& tool, std::string_view arguments) {
    std::string error;
    const auto parsed = parse_json(arguments, error);
    EXPECT_TRUE(parsed) << error;
    ToolCall call = tools.call(tool, parsed ? *parsed : Json::object());
    EXPECT_FALSE(call.result) << tool << " " << arguments;
    EXPECT_FALSE(call.refused.empty()) << tool << " " << arguments;
    return call.refused;
  }
};

// The design: the tools built (history is not yet) with schemas that together cost under 1,500
// tokens, so roughly 6,000 bytes.
TEST(McpTools, ListsItsToolsInLittleSpace) {
  const Json list = tool_list();
  ASSERT_TRUE(list.is_array());
  std::vector<std::string> names;
  for (const Json& tool : list.items()) {
    names.push_back(tool.find("name")->text());
    EXPECT_FALSE(tool.find("description")->text().empty());
    const Json* schema = tool.find("inputSchema");
    ASSERT_TRUE(schema && schema->is_object());
    EXPECT_EQ(schema->find("type")->text(), "object");
    ASSERT_TRUE(schema->find("properties") && schema->find("properties")->find("budget")) << names.back();
  }
  EXPECT_EQ(names, (std::vector<std::string>{"map", "find", "show", "brief", "refs", "grep"}));
  EXPECT_LT(write_json(list).size(), 6000u) << write_json(list);
  const auto required = [&](std::size_t i) { return write_json(*list.items()[i].find("inputSchema")->find("required")); };
  // find takes a name, words, or neither when it lists by kind or path.
  EXPECT_EQ(list.items()[1].find("inputSchema")->find("required"), nullptr);
  EXPECT_NE(list.items()[1].find("inputSchema")->find("properties")->find("about"), nullptr);
  EXPECT_EQ(required(2), "[\"target\"]");
  EXPECT_EQ(required(3), "[\"name\"]");
  EXPECT_EQ(required(4), "[\"target\"]");
  EXPECT_EQ(required(5), "[\"pattern\"]");
}

// Each tool answers as the query it is over, its paths taken from the session's directory.
TEST(McpTools, AnswersAsTheQueriesDo) {
  World w;
  const store::Snapshot& snap = w.snapshot();
  const auto same = [](const ToolResult& got, const std::string& want) {
    EXPECT_FALSE(got.error) << got.text;
    EXPECT_EQ(got.text, want);
    EXPECT_FALSE(want.empty());
  };
  same(w.answer("map", "{}"), query::map(w.files, kRoot, snap, {.path = "net"}).text);
  same(w.answer("map", R"({"path":"../app/main.py","budget":50})"), query::map(w.files, kRoot, snap, {.path = "app/main.py", .budget = 50}).text);
  same(w.answer("find", R"({"name":"open","kind":["method"],"lang":"cpp","path":"."})"),
       query::find(snap, {.name = "open", .kinds = {core::SymbolKind::method}, .languages = {core::Language::cpp}, .paths = {"net"}}).text);
  same(w.answer("find", R"({"name":"main","path":["..","*.h"]})"), query::find(snap, {.name = "main"}).text);
  same(w.answer("find", R"({"about":"open session","lang":"cpp"})"), query::find(snap, {.about = "open session", .languages = {core::Language::cpp}}).text);
  same(w.answer("find", R"({"kind":"class","path":"."})"), query::find(snap, {.kinds = {core::SymbolKind::class_}, .paths = {"net"}}).text);
  same(w.answer("show", R"({"target":"session.h:3-6"})"), query::show(w.files, kRoot, snap, {.target = "net/session.h:3-6"}).text);
  same(w.answer("show", R"({"target":"Session","path":"*.h","budget":100})"),
       query::show(w.files, kRoot, snap, {.target = "Session", .paths = {"net/*.h"}, .budget = 100}).text);
  same(w.answer("brief", R"({"name":"Session::open"})"), query::brief(w.files, kRoot, snap, {.name = "Session::open"}).text);
  same(w.answer("brief", R"({"name":"open","path":"*.h","budget":100})"),
       query::brief(w.files, kRoot, snap, {.name = "open", .paths = {"net/*.h"}, .budget = 100}).text);
  same(w.answer("refs", R"({"target":"Session::open"})"), query::refs(w.files, kRoot, snap, {.target = "Session::open"}).text);
  same(w.answer("refs", R"({"target":"open","kind":"callers","path":"dialer.cpp"})"),
       query::refs(w.files, kRoot, snap, {.target = "open", .kind = query::RefsKind::callers, .paths = {"net/dialer.cpp"}}).text);
  same(w.answer("refs", R"({"target":"session.h","kind":"includes"})"),
       query::refs(w.files, kRoot, snap, {.target = "net/session.h", .kind = query::RefsKind::includes}).text);
  same(w.answer("grep", R"({"pattern":"open(","literal":true,"context":1,"lang":["cpp"]})"),
       query::grep(w.files, kRoot, snap, {.pattern = "open(", .literal = true, .paths = {"net"}, .languages = {core::Language::cpp}, .context = 1}).text);
  same(w.answer("grep", R"({"pattern":"GETCWD","ignore_case":true,"path":"../app"})"),
       query::grep(w.files, kRoot, snap, {.pattern = "GETCWD", .ignore_case = true, .paths = {"app"}}).text);
  // A query that finds nothing succeeds with its empty answer.
  const ToolResult none = w.answer("find", R"({"name":"nothing_by_this_name"})");
  EXPECT_FALSE(none.error);
  EXPECT_EQ(none.text, query::find(snap, {.name = "nothing_by_this_name"}).text);
}

TEST(McpTools, RefusesArgumentsItCannotTake) {
  World w;
  w.refused("history", "{}");
  w.refused("find", R"({"about":7})");
  w.refused("find", R"({"name":7})");
  w.refused("find", R"({"name":"a","kind":"gadget"})");
  w.refused("find", R"({"name":"a","lang":"cobol"})");
  w.refused("find", R"({"name":"a","path":[1]})");
  w.refused("find", R"({"name":"a","colour":"red"})");
  w.refused("map", R"({"path":["a","b"]})");
  w.refused("map", R"({"budget":-1})");
  w.refused("map", R"({"budget":1.5})");
  w.refused("map", R"({"budget":"800"})");
  w.refused("show", R"({"path":"x"})");
  w.refused("brief", "{}");
  w.refused("brief", R"({"name":"a","kind":"callers"})");
  w.refused("refs", R"({"target":"a","kind":"friends"})");
  w.refused("grep", R"({"pattern":"a","literal":"yes"})");
  w.refused("grep", R"({"pattern":"a","context":-2})");
  EXPECT_NE(w.refused("grep", R"({"pattern":"a","colour":"red"})").find("colour"), std::string::npos);
  EXPECT_EQ(w.refreshes, 0);
}

// A question that cannot be answered is the tool's error, saying why, not the protocol's.
TEST(McpTools, AQuestionItCannotAnswerIsAToolError) {
  World w;
  const ToolResult outside = w.answer("map", R"({"path":"../../elsewhere"})");
  EXPECT_TRUE(outside.error);
  EXPECT_NE(outside.text.find("outside /w/r"), std::string::npos) << outside.text;
  EXPECT_TRUE(w.answer("show", R"({"target":"/etc/hosts:1"})").error);
  EXPECT_TRUE(w.answer("grep", R"({"pattern":"(unclosed"})").error);
  EXPECT_TRUE(w.answer("find", "{}").error);
  EXPECT_TRUE(w.answer("find", R"({"about":"the of"})").error);
  w.unavailable = true;
  const ToolResult none = w.answer("find", R"({"name":"open"})");
  EXPECT_TRUE(none.error);
  EXPECT_NE(none.text.find("HOME is not set"), std::string::npos) << none.text;
}

TEST(McpTools, AnAnswerFromAStaleIndexSaysSo) {
  World w;
  const std::string fresh = w.answer("find", R"({"name":"open"})").text;
  w.stale = "the disk is full";
  const ToolResult stale = w.answer("find", R"({"name":"open"})");
  EXPECT_FALSE(stale.error);
  EXPECT_EQ(stale.text, "the index could not be refreshed (the disk is full); answering from it as it stands\n" + fresh);
  EXPECT_EQ(w.refreshes, 2);
}

// Each answer carries its marks for the call log, which the wire never sees.
TEST(McpTools, MarksWhatAnAnswerWas) {
  World w;
  w.files.put(kRoot + "/net/relay.cpp", "template <class T>\nbool relay(T& peer) {\n  return peer.open(\"b\");\n}\n");
  EXPECT_EQ(w.answer("find", R"({"name":"Session"})").marks, 0u);
  EXPECT_EQ(w.answer("find", R"({"name":"nothing_by_this_name"})").marks, unsigned{mark_empty});
  EXPECT_EQ(w.answer("find", R"({"name":"Sess"})").marks, unsigned{mark_fallback});
  EXPECT_EQ(w.answer("find", R"({"name":"Sess*"})").marks, 0u);
  EXPECT_EQ(w.answer("find", R"({"name":"Sesion"})").marks, unsigned{mark_fallback});
  EXPECT_EQ(w.answer("map", R"({"path":"../app"})").marks, 0u);
  EXPECT_EQ(w.answer("show", R"({"target":"Session"})").marks, 0u);
  EXPECT_EQ(w.answer("show", R"({"target":"Nobody"})").marks, unsigned{mark_empty});
  EXPECT_EQ(w.answer("grep", R"({"pattern":"open"})").marks, 0u);
  EXPECT_EQ(w.answer("grep", R"({"pattern":"no such text anywhere"})").marks, unsigned{mark_empty});
  EXPECT_EQ(w.answer("refs", R"({"target":"nobody_calls_this"})").marks, unsigned{mark_empty});
  const ToolResult refs = w.answer("refs", R"({"target":"Session::open"})");
  ASSERT_NE(refs.text.find("matched by name only"), std::string::npos) << refs.text;
  EXPECT_EQ(refs.marks, unsigned{mark_name_only});
  const ToolResult brief = w.answer("brief", R"({"name":"Session::open"})");
  ASSERT_NE(brief.text.find("matched by name only"), std::string::npos) << brief.text;
  EXPECT_EQ(brief.marks, unsigned{mark_name_only});
  EXPECT_EQ(w.answer("refs", R"({"target":"connect"})").marks & mark_name_only, 0u);
  w.stale = "the disk is full";
  EXPECT_EQ(w.answer("find", R"({"name":"nothing_by_this_name"})").marks, unsigned{mark_empty | mark_stale});
  EXPECT_EQ(w.answer("find", R"({"name":"Session"})").marks, unsigned{mark_stale});
}

// A call may name another tree by `root`: it is answered from that tree's index, its paths from
// that tree's top, and its first line says which tree and at what HEAD.
TEST(McpTools, AnotherRootIsAnsweredFromItsOwnIndexAndSaysSo) {
  World w;
  const store::Snapshot& snap = w.other_snapshot();
  const std::string head = "root /w/o at main 1234567\n";
  const auto same = [](const ToolResult& got, const std::string& want) {
    EXPECT_FALSE(got.error) << got.text;
    EXPECT_EQ(got.text, want);
    EXPECT_EQ(got.root, kOther);
  };
  same(w.answer("map", R"({"root":"/w/o"})"), head + query::map(w.files, kOther, snap, {}).text);
  same(w.answer("map", R"({"root":"other","path":"lib/pool.h"})"), head + query::map(w.files, kOther, snap, {.path = "lib/pool.h"}).text);
  same(w.answer("find", R"({"root":"/w/o","name":"open","path":"lib"})"), head + query::find(snap, {.name = "open", .paths = {"lib"}}).text);
  same(w.answer("show", R"({"root":"/w/o","target":"lib/pool.h:3-6"})"), head + query::show(w.files, kOther, snap, {.target = "lib/pool.h:3-6"}).text);
  same(w.answer("brief", R"({"root":"/w/o","name":"Pool::open"})"), head + query::brief(w.files, kOther, snap, {.name = "Pool::open"}).text);
  same(w.answer("refs", R"({"root":"/w/o","target":"Pool::open","kind":"callers"})"),
       head + query::refs(w.files, kOther, snap, {.target = "Pool::open", .kind = query::RefsKind::callers}).text);
  same(w.answer("refs", R"({"root":"/w/o","target":"lib/pool.h","kind":"includes"})"),
       head + query::refs(w.files, kOther, snap, {.target = "lib/pool.h", .kind = query::RefsKind::includes}).text);
  // grep with no path searches the whole tree named, not the session's directory within it.
  same(w.answer("grep", R"({"root":"/w/o","pattern":"open"})"), head + query::grep(w.files, kOther, snap, {.pattern = "open"}).text);
  EXPECT_EQ(w.roots_asked.front(), "/w/o");
  EXPECT_EQ(w.roots_asked[1], "other");
}

TEST(McpTools, TheSessionsOwnRootSaysNothingOfItself) {
  World w;
  const ToolResult own = w.answer("find", R"({"name":"open"})");
  EXPECT_EQ(own.text.find("root "), std::string::npos) << own.text;
  EXPECT_EQ(own.root, kRoot);
  EXPECT_EQ(w.roots_asked, (std::vector<std::string>{""}));
}

TEST(McpTools, ARootThatCannotBeTakenIsAToolErrorSayingWhy) {
  World w;
  const ToolResult far = w.answer("find", R"({"root":"/elsewhere","name":"open"})");
  EXPECT_TRUE(far.error);
  EXPECT_NE(far.text.find("/elsewhere is outside"), std::string::npos) << far.text;
  w.refused("find", R"({"root":7,"name":"open"})");
  const ToolResult outside = w.answer("map", R"({"root":"/w/o","path":"../r"})");
  EXPECT_TRUE(outside.error);
  EXPECT_NE(outside.text.find("outside /w/o"), std::string::npos) << outside.text;
}

TEST(McpTools, EveryToolTakesARoot) {
  const Json list = tool_list();
  for (const Json& tool : list.items()) {
    EXPECT_NE(tool.find("inputSchema")->find("properties")->find("root"), nullptr) << tool.find("name")->text();
  }
}

}  // namespace
}  // namespace argus::mcp

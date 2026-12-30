//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include "argus/mcp/server.h"
#include "argus/test/fakes/fakes.h"

namespace argus::mcp {
namespace {

Json tool_list() {
  Json tool = Json::object();
  tool.set("name", Json::string("echo"));
  tool.set("description", Json::string("Says it back."));
  tool.set("inputSchema", Json::object({{"type", Json::string("object")}}));
  return Json::array({tool});
}

// echo answers with its text argument; "fail" makes it a tool error; another tool is refused.
Server make_server(std::vector<std::string>* calls = nullptr) {
  return Server(
      tool_list(),
      [calls](const std::string& name, const Json& arguments) {
        if (calls) calls->push_back(name);
        ToolCall call;
        if (name != "echo") {
          call.refused = "no tool named " + name;
          return call;
        }
        const Json* text = arguments.find("text");
        if (!text || !text->is_string()) {
          call.refused = "echo needs text";
          return call;
        }
        call.result = ToolResult{text->text(), text->text() == "fail"};
        return call;
      },
      "1.2.3");
}

Json answer(Server& server, std::string_view message) {
  const auto line = server.handle(message);
  EXPECT_TRUE(line) << message;
  if (!line) return Json();
  EXPECT_EQ(line->find('\n'), std::string::npos);
  std::string error;
  const auto value = parse_json(*line, error);
  EXPECT_TRUE(value) << *line;
  return value ? *value : Json();
}

std::int64_t error_code(const Json& response) {
  const Json* error = response.find("error");
  if (!error || !error->find("code")) return 0;
  return error->find("code")->as_integer().value_or(0);
}

TEST(McpServer, Initializes) {
  Server server = make_server();
  const Json response =
      answer(server, R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","capabilities":{},"clientInfo":{"name":"c"}}})");
  EXPECT_EQ(response.find("jsonrpc")->text(), "2.0");
  EXPECT_EQ(response.find("id")->text(), "1");
  const Json* result = response.find("result");
  ASSERT_TRUE(result);
  EXPECT_EQ(result->find("protocolVersion")->text(), "2025-03-26");
  ASSERT_TRUE(result->find("capabilities") && result->find("capabilities")->find("tools"));
  EXPECT_EQ(result->find("serverInfo")->find("name")->text(), "argus");
  EXPECT_EQ(result->find("serverInfo")->find("version")->text(), "1.2.3");
  // A version it does not speak gets the newest it does.
  const Json newer = answer(server, R"({"jsonrpc":"2.0","id":"a","method":"initialize","params":{"protocolVersion":"2099-01-01"}})");
  EXPECT_EQ(newer.find("id")->text(), "a");
  EXPECT_EQ(newer.find("result")->find("protocolVersion")->text(), protocol_versions[0]);
}

TEST(McpServer, NotificationsGetNoAnswer) {
  Server server = make_server();
  EXPECT_FALSE(server.handle(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"));
  EXPECT_FALSE(server.handle(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":3}})"));
  EXPECT_FALSE(server.handle(R"({"jsonrpc":"2.0","method":"no/such/thing"})"));
  // A response from the client (to a request the server never makes) is ignored too.
  EXPECT_FALSE(server.handle(R"({"jsonrpc":"2.0","id":9,"result":{}})"));
}

TEST(McpServer, PingsAndListsTools) {
  Server server = make_server();
  const Json ping = answer(server, R"({"jsonrpc":"2.0","id":2,"method":"ping"})");
  ASSERT_TRUE(ping.find("result"));
  EXPECT_TRUE(ping.find("result")->is_object());
  const Json list = answer(server, R"({"jsonrpc":"2.0","id":3,"method":"tools/list","params":{}})");
  EXPECT_EQ(write_json(*list.find("result")), "{\"tools\":" + write_json(tool_list()) + "}");
}

TEST(McpServer, CallsTools) {
  std::vector<std::string> calls;
  Server server = make_server(&calls);
  const Json ok = answer(server, R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"echo","arguments":{"text":"hello\nthere"}}})");
  EXPECT_EQ(write_json(*ok.find("result")), R"({"content":[{"type":"text","text":"hello\nthere"}],"isError":false})");
  const Json failed = answer(server, R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"echo","arguments":{"text":"fail"}}})");
  EXPECT_EQ(write_json(*failed.find("result")), R"({"content":[{"type":"text","text":"fail"}],"isError":true})");
  // No arguments is an empty object.
  const Json bare = answer(server, R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"echo"}})");
  EXPECT_EQ(error_code(bare), -32602);
  EXPECT_NE(bare.find("error")->find("message")->text().find("echo needs text"), std::string::npos);
  EXPECT_EQ(error_code(answer(server, R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"other","arguments":{}}})")), -32602);
  EXPECT_EQ(error_code(answer(server, R"({"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"arguments":{}}})")), -32602);
  EXPECT_EQ(error_code(answer(server, R"({"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"echo","arguments":[1]}})")), -32602);
  EXPECT_EQ(calls, (std::vector<std::string>{"echo", "echo", "echo", "other"}));
}

TEST(McpServer, RefusesWhatIsNotARequest) {
  Server server = make_server();
  const Json parse = answer(server, "{not json");
  EXPECT_EQ(error_code(parse), -32700);
  EXPECT_TRUE(parse.find("id") && parse.find("id")->is_null());
  EXPECT_EQ(error_code(answer(server, R"([{"jsonrpc":"2.0","id":1,"method":"ping"}])")), -32600);
  EXPECT_EQ(error_code(answer(server, R"("ping")")), -32600);
  EXPECT_EQ(error_code(answer(server, R"({"jsonrpc":"1.0","id":1,"method":"ping"})")), -32600);
  EXPECT_EQ(error_code(answer(server, R"({"jsonrpc":"2.0","id":1,"method":7})")), -32600);
  EXPECT_EQ(error_code(answer(server, R"({"jsonrpc":"2.0","id":{},"method":"ping"})")), -32600);
  const Json unknown = answer(server, R"({"jsonrpc":"2.0","id":10,"method":"resources/list"})");
  EXPECT_EQ(error_code(unknown), -32601);
  EXPECT_EQ(unknown.find("id")->text(), "10");
}

TEST(McpServer, ServesUntilTheStreamEnds) {
  test::FakeStream stream(
      "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}\r\n"
      "\n"
      "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n" +
      std::string(max_message_bytes + 1, ' ') + "\n{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}");
  Server server = make_server();
  int after = 0;
  server.serve(stream, [&] { ++after; });
  EXPECT_EQ(stream.output,
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}\n"
            "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"the message is longer than 1048576 bytes\"}}\n"
            "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{}}\n");
  EXPECT_EQ(after, 3);
}

TEST(McpServer, StopsWhenTheClientHasGone) {
  test::FakeStream stream("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}\n{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}\n");
  stream.gone = true;
  Server server = make_server();
  int after = 0;
  server.serve(stream, [&] { ++after; });
  EXPECT_EQ(after, 0);
  EXPECT_TRUE(stream.output.empty());
}

// The design: a server moves to a new binary "at the next quiet moment", not on the answer after
// the next. While no input comes, `idle` runs each tick; never while input waits unread, and
// never before an answer it owes is written.
TEST(McpServer, RunsIdleWhileNoInputComes) {
  test::FakeStream stream("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}\n{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}\n");
  stream.silences = {2, 0, 3};
  Server server = make_server();
  std::string seen;
  server.serve(stream, [&] { seen += "a"; }, [&] { seen += "i" + std::to_string(stream.output.size()); });
  EXPECT_EQ(seen, "i0i0aai74i74i74") << "two ticks before the first message, none while the second waits, three before the end";
  EXPECT_EQ(stream.waited_on_buffered, 0u) << "input in the buffer is read, not waited for";
}

// The design ("A running server upgrades itself"): initialize declares that the tool list may
// change, so that a server resumed by a later binary can say its tools changed.
TEST(McpServer, DeclaresThatItsToolsMayChange) {
  Server server = make_server();
  const Json response = answer(server, R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})");
  const Json* tools = response.find("result")->find("capabilities")->find("tools");
  ASSERT_TRUE(tools && tools->find("listChanged"));
  EXPECT_EQ(write_json(*tools->find("listChanged")), "true");
}

// What initialize told the server is kept, to be carried into the binary that replaces it.
TEST(McpServer, KeepsWhatInitializeSaid) {
  Server server = make_server();
  EXPECT_TRUE(server.state().is_null()) << "nothing before initialize";
  answer(
      server,
      R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","capabilities":{"roots":{}},"clientInfo":{"name":"c","version":"9"}}})");
  const Json state = server.state();
  ASSERT_TRUE(state.is_object());
  EXPECT_EQ(state.find("protocolVersion")->text(), "2025-03-26");
  EXPECT_EQ(write_json(*state.find("clientInfo")), R"({"name":"c","version":"9"})");
  EXPECT_EQ(write_json(*state.find("capabilities")), R"({"roots":{}})");
  ASSERT_TRUE(state.find("tools") && state.find("tools")->is_string());
  EXPECT_EQ(state.find("tools")->text().size(), 16u) << "a digest of the tool list advertised";
  // A client's information too large to carry is left out, not cut.
  answer(server, R"({"jsonrpc":"2.0","id":2,"method":"initialize","params":{"protocolVersion":"2025-03-26","clientInfo":{"name":")" + std::string(20000, 'x') +
                     R"("}}})");
  EXPECT_FALSE(server.state().find("clientInfo"));
}

// A resumed server holds the state it was given, and serves without a second initialize; with
// the tool list it advertised, it says nothing first.
TEST(McpServer, AResumedServerAnswersAsTheOneBefore) {
  Server before = make_server();
  answer(before, R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","clientInfo":{"name":"c"}}})");
  Server after = make_server();
  after.resume(before.state());
  EXPECT_EQ(write_json(after.state()), write_json(before.state()));
  test::FakeStream stream("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"text\":\"hi\"}}}\n");
  after.serve(stream, [] {});
  EXPECT_EQ(stream.output, "{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"hi\"}],\"isError\":false}}\n");
}

// A resumed server whose tools differ from those advertised says so before anything else.
TEST(McpServer, AResumedServerSaysWhenItsToolsChanged) {
  Server before = make_server();
  answer(before, R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})");
  Json more = tool_list();
  Json extra = Json::object();
  extra.set("name", Json::string("other"));
  more.push(std::move(extra));
  Server after(std::move(more), [](const std::string&, const Json&) { return ToolCall{}; }, "1.2.4");
  after.resume(before.state());
  test::FakeStream stream("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}\n");
  after.serve(stream, [] {});
  EXPECT_EQ(stream.output,
            "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/tools/list_changed\"}\n"
            "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{}}\n");
  // A server never initialized has advertised nothing, and says nothing.
  Server fresh = make_server();
  fresh.resume(Json());
  test::FakeStream quiet("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"ping\"}\n");
  fresh.serve(quiet, [] {});
  EXPECT_EQ(quiet.output, "{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":{}}\n");
}

}  // namespace
}  // namespace argus::mcp

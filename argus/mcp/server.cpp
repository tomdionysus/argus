//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/server.h"

#include <cstdint>

namespace argus::mcp {

namespace {

std::string respond(const Json& id, Json result) {
  return write_json(Json::object({{"jsonrpc", Json::string("2.0")}, {"id", id}, {"result", std::move(result)}}));
}

std::string fail(const Json& id, std::int64_t code, std::string message) {
  Json error = Json::object({{"code", Json::number(code)}, {"message", Json::string(std::move(message))}});
  return write_json(Json::object({{"jsonrpc", Json::string("2.0")}, {"id", id}, {"error", std::move(error)}}));
}

constexpr std::int64_t kParseError = -32700;
constexpr std::int64_t kInvalidRequest = -32600;
constexpr std::int64_t kMethodNotFound = -32601;
constexpr std::int64_t kInvalidParams = -32602;

}  // namespace

namespace {

constexpr std::size_t kMaxKept = 4096;  // bytes of the client's information, or capabilities, carried on

std::string digest_of(const Json& value) {
  std::uint64_t hash = 14695981039346656037ull;  // FNV-1a
  for (const unsigned char c : write_json(value)) {
    hash ^= c;
    hash *= 1099511628211ull;
  }
  static constexpr char digits[] = "0123456789abcdef";
  std::string out(16, '0');
  for (int i = 15; i >= 0; --i, hash >>= 4) out[static_cast<std::size_t>(i)] = digits[hash & 15];
  return out;
}

}  // namespace

Server::Server(Json tools, Call call, std::string version)
    : _tools(std::move(tools)), _call(std::move(call)), _version(std::move(version)), _digest(digest_of(_tools)) {}

void Server::resume(const Json& state) {
  _state = state;
  const Json* tools = state.find("tools");
  _announce = tools && tools->is_string() && tools->text() != _digest;
}

std::optional<std::string> Server::handle(std::string_view message) {
  std::string error;
  const auto request = parse_json(message, error);
  if (!request) return fail(Json(), kParseError, "not JSON: " + error);
  if (!request->is_object()) return fail(Json(), kInvalidRequest, request->is_array() ? "batches are not taken" : "a request is an object");
  const Json* id = request->find("id");
  const Json* method = request->find("method");
  // A response from the client: the server sends no requests, so there is nothing to match.
  if (!method && id && (request->find("result") || request->find("error"))) return std::nullopt;
  const Json* version = request->find("jsonrpc");
  if (!version || !version->is_string() || version->text() != "2.0") return fail(id ? *id : Json(), kInvalidRequest, "jsonrpc must be \"2.0\"");
  if (id && id->type() != Json::Type::string && id->type() != Json::Type::number) return fail(Json(), kInvalidRequest, "an id is a string or a number");
  if (!method || !method->is_string()) return fail(id ? *id : Json(), kInvalidRequest, "a request names its method");
  if (!id) return std::nullopt;  // a notification: none needs an answer

  const std::string& name = method->text();
  const Json kNoParams = Json::object();
  const Json* params = request->find("params");
  if (!params) params = &kNoParams;

  if (name == "initialize") {
    std::string_view chosen = protocol_versions[0];
    if (const Json* asked = params->find("protocolVersion"); asked && asked->is_string()) {
      for (const std::string_view v : protocol_versions) {
        if (asked->text() == v) chosen = v;
      }
    }
    _state = Json::object({{"protocolVersion", Json::string(std::string(chosen))}});
    for (const char* kept : {"clientInfo", "capabilities"}) {
      if (const Json* value = params->find(kept); value && value->is_object() && write_json(*value).size() <= kMaxKept) _state.set(kept, *value);
    }
    _state.set("tools", Json::string(_digest));
    Json result = Json::object();
    result.set("protocolVersion", Json::string(std::string(chosen)));
    result.set("capabilities", Json::object({{"tools", Json::object({{"listChanged", Json::boolean(true)}})}}));
    result.set("serverInfo", Json::object({{"name", Json::string("argus")}, {"version", Json::string(_version)}}));
    return respond(*id, std::move(result));
  }
  if (name == "ping") return respond(*id, Json::object());
  if (name == "tools/list") return respond(*id, Json::object({{"tools", _tools}}));
  if (name == "tools/call") {
    const Json* tool = params->find("name");
    if (!tool || !tool->is_string()) return fail(*id, kInvalidParams, "tools/call names its tool");
    const Json* arguments = params->find("arguments");
    if (!arguments) arguments = &kNoParams;
    if (!arguments->is_object()) return fail(*id, kInvalidParams, "a tool's arguments are an object");
    ToolCall call = _call(tool->text(), *arguments);
    if (!call.result) return fail(*id, kInvalidParams, call.refused);
    Json content = Json::array({Json::object({{"type", Json::string("text")}, {"text", Json::string(std::move(call.result->text))}})});
    return respond(*id, Json::object({{"content", std::move(content)}, {"isError", Json::boolean(call.result->error)}}));
  }
  return fail(*id, kMethodNotFound, "no method " + name);
}

void Server::serve(port::Stream& stream, const std::function<void()>& after, const std::function<void()>& idle) {
  if (_announce) {
    _announce = false;
    if (!stream.write("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/tools/list_changed\"}\n")) return;
  }
  std::string line;
  for (;;) {
    if (idle) {
      while (!stream.waiting() && !stream.input_within(kIdleTick)) idle();
    }
    const port::Stream::Read read = stream.read_line(max_message_bytes, line);
    if (read == port::Stream::Read::end) return;
    std::optional<std::string> answer;
    if (read == port::Stream::Read::too_long) {
      answer = fail(Json(), kParseError, "the message is longer than " + std::to_string(max_message_bytes) + " bytes");
    } else if (line.find_first_not_of(" \t\r") != std::string::npos) {
      answer = handle(line);
    }
    if (!answer) continue;
    if (!stream.write(*answer + "\n")) return;
    after();
  }
}

}  // namespace argus::mcp

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// MCP over JSON-RPC 2.0, one message a line: initialize, ping, tools/list and tools/call. The
// tools themselves are handed in, so the protocol is tested without an index.

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "argus/mcp/json.h"
#include "argus/port/stream.h"

namespace argus::mcp {

// The longest request line read; a longer one is answered with a parse error.
inline constexpr std::size_t max_message_bytes = 1 << 20;

// The protocol versions spoken, newest first.
inline constexpr std::string_view protocol_versions[] = {"2025-06-18", "2025-03-26", "2024-11-05"};

// A tool's answer: its text, and whether the question could not be answered.
struct ToolResult {
  std::string text;
  bool error = false;
  unsigned marks = 0;  // CallMark bits, for the call log; never sent
};

// A call to a tool by a name not in the list, or with arguments it cannot take, answers with
// nothing and the reason, and the server gives a JSON-RPC invalid-params error.
struct ToolCall {
  std::optional<ToolResult> result;
  std::string refused;
};

class Server {
 public:
  using Call = std::function<ToolCall(const std::string& name, const Json& arguments)>;

  // `tools` is tools/list's array of tool descriptions; `version` the server's.
  Server(Json tools, Call call, std::string version) : _tools(std::move(tools)), _call(std::move(call)), _version(std::move(version)) {}

  // The response line to one message, without its newline, or nothing for a notification.
  std::optional<std::string> handle(std::string_view message);

  // Answers each message until the client closes the stream or goes; `after` runs once each
  // answer has been written.
  void serve(port::Stream& stream, const std::function<void()>& after);

 private:
  Json _tools;
  Call _call;
  std::string _version;
};

}  // namespace argus::mcp

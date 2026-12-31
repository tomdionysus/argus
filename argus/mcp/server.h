//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// MCP over JSON-RPC 2.0, one message a line: initialize, ping, tools/list and tools/call. The
// tools themselves are handed in, so the protocol is tested without an index.

#include <chrono>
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
inline constexpr std::chrono::milliseconds kIdleTick{1000};

// The protocol versions spoken, newest first.
inline constexpr std::string_view protocol_versions[] = {"2025-06-18", "2025-03-26", "2024-11-05"};

// A tool's answer: its text, and whether the question could not be answered.
struct ToolResult {
  std::string text;
  bool error = false;
  unsigned marks = 0;  // CallMark bits, for the call log; never sent
  std::string root{};  // the root answered from, for the call log; never sent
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
  Server(Json tools, Call call, std::string version);

  // The response line to one message, without its newline, or nothing for a notification.
  std::optional<std::string> handle(std::string_view message);

  // Answers each message until the client closes the stream or goes; `after` runs once each
  // answer has been written, and `idle` each `kIdleTick` that passes with no input waiting and
  // every answer written.
  void serve(port::Stream& stream, const std::function<void()>& after, const std::function<void()>& idle = {});

  // What the server kept from initialize, to be carried into a binary that replaces it: the
  // protocol version, the client's information and capabilities, and a digest of the tools it
  // advertised. Null before initialize.
  const Json& state() const { return _state; }
  // Takes up a state another server kept, as if this one had seen its initialize. If the tools
  // advertised then differ from this server's, serve first says the list changed.
  void resume(const Json& state);

 private:
  Json _tools;
  Call _call;
  std::string _version;
  std::string _digest;  // of _tools
  Json _state;
  bool _announce = false;
};

}  // namespace argus::mcp

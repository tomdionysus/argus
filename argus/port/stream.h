//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The stream port: the MCP client's end of the conversation, newline-delimited messages in and
// out. The real adapter is stdin and stdout.

#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>

namespace argus::port {

class Stream {
 public:
  enum class Read { line, too_long, end };

  virtual ~Stream() = default;

  // The next line, without its newline (or a carriage return before it). A line longer than `max`
  // is read to its newline and dropped: too_long. A last line without a newline is still a line.
  // Waits for the client with no deadline: that wait is the session itself, which the client ends
  // by closing the stream (end), not a wait on work. Called from one thread.
  virtual Read read_line(std::size_t max, std::string& line) = 0;

  // Writes all of `text` and flushes it; false when the client has gone. Blocks only while the
  // client's pipe is full. Called from one thread.
  virtual bool write(std::string_view text) = 0;

  // Whether there is something to read, a line or the end, within `wait`: at once when input
  // waits in the stream's buffer or the pipe. A wait on the client, with its deadline, so that the
  // reading thread can act between messages. Called from the reading thread.
  virtual bool input_within(std::chrono::milliseconds wait) = 0;

  // Whether input already read from the client waits in the stream's own buffer. Bytes still in
  // the pipe are not counted: they outlive the process. Called from the reading thread.
  virtual bool waiting() const = 0;
};

}  // namespace argus::port

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The log port, and the scoped logger every component writes through. Logs go to stderr in the
// real adapter: stdout carries the MCP protocol.

#include <string>
#include <string_view>

namespace argus::port {

enum class Level { debug, info, warning, error };

class LogSink {
 public:
  virtual ~LogSink() = default;
  virtual void write(Level level, std::string_view scope, std::string_view message) = 0;
};

class Logger {
 public:
  Logger(LogSink& sink, std::string scope) : _sink(sink), _scope(std::move(scope)) {}
  void debug(std::string_view message) const { _sink.write(Level::debug, _scope, message); }
  void info(std::string_view message) const { _sink.write(Level::info, _scope, message); }
  void warning(std::string_view message) const { _sink.write(Level::warning, _scope, message); }
  void error(std::string_view message) const { _sink.write(Level::error, _scope, message); }

 private:
  LogSink& _sink;
  std::string _scope;
};

}  // namespace argus::port

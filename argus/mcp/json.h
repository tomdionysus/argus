//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// JSON as MCP carries it, by hand. The parser reads untrusted bytes: bounded in depth and size,
// refusing what RFC 8259 does not allow. A number keeps the text it was written as, so a request's
// id goes back exactly as it came. The writer gives valid UTF-8 whatever it is handed, since a
// file's text need not be: an invalid byte becomes U+FFFD.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace argus::mcp {

inline constexpr std::size_t max_json_depth = 64;

class Json {
 public:
  enum class Type : std::uint8_t { null, boolean, number, string, array, object };

  Json() = default;
  static Json boolean(bool value);
  static Json number(std::int64_t value);
  static Json string(std::string value);
  static Json array(std::vector<Json> items = {});
  static Json object(std::vector<std::pair<std::string, Json>> members = {});

  Type type() const { return _type; }
  bool is_null() const { return _type == Type::null; }
  bool is_string() const { return _type == Type::string; }
  bool is_array() const { return _type == Type::array; }
  bool is_object() const { return _type == Type::object; }

  // The value of a boolean, the text of a string or of a number as written.
  bool as_bool() const { return _flag; }
  const std::string& text() const { return _text; }
  // A number that is a whole one and fits; nothing otherwise, or for another type.
  std::optional<std::int64_t> as_integer() const;

  const std::vector<Json>& items() const { return _items; }
  const std::vector<std::pair<std::string, Json>>& members() const { return _members; }
  // The member of that name (the last, if it is repeated), or nothing.
  const Json* find(std::string_view name) const;

  // For building: appends to an array, sets a member of an object.
  Json& push(Json item);
  Json& set(std::string name, Json value);

 private:
  Type _type = Type::null;
  bool _flag = false;
  std::string _text;
  std::vector<Json> _items;
  std::vector<std::pair<std::string, Json>> _members;

  friend class JsonParser;
};

// One JSON text, surrounding whitespace allowed; nothing, with the reason in error, if it is not.
std::optional<Json> parse_json(std::string_view text, std::string& error);

// Compact, on one line: no raw newline survives, as MCP's stdio framing needs.
std::string write_json(const Json& value);

// Two spaces a level, as Claude Code writes its settings; no newline after the last line.
std::string write_json_indented(const Json& value);

}  // namespace argus::mcp

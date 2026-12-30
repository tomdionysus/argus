//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/json.h"

#include <limits>

namespace argus::mcp {

Json Json::boolean(bool value) {
  Json j;
  j._type = Type::boolean;
  j._flag = value;
  return j;
}

Json Json::number(std::int64_t value) {
  Json j;
  j._type = Type::number;
  j._text = std::to_string(value);
  return j;
}

Json Json::string(std::string value) {
  Json j;
  j._type = Type::string;
  j._text = std::move(value);
  return j;
}

Json Json::array(std::vector<Json> items) {
  Json j;
  j._type = Type::array;
  j._items = std::move(items);
  return j;
}

Json Json::object(std::vector<std::pair<std::string, Json>> members) {
  Json j;
  j._type = Type::object;
  j._members = std::move(members);
  return j;
}

std::optional<std::int64_t> Json::as_integer() const {
  if (_type != Type::number || _text.empty()) return std::nullopt;
  const bool negative = _text[0] == '-';
  std::uint64_t value = 0;
  for (std::size_t i = negative ? 1 : 0; i < _text.size(); ++i) {
    const char c = _text[i];
    if (c < '0' || c > '9') return std::nullopt;  // a fraction or an exponent
    if (value > (std::numeric_limits<std::uint64_t>::max() - 9) / 10) return std::nullopt;
    value = value * 10 + static_cast<std::uint64_t>(c - '0');
  }
  const std::uint64_t limit = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  if (value > limit + (negative ? 1 : 0)) return std::nullopt;
  return negative ? static_cast<std::int64_t>(0 - value) : static_cast<std::int64_t>(value);
}

const Json* Json::find(std::string_view name) const {
  for (auto it = _members.rbegin(); it != _members.rend(); ++it) {
    if (it->first == name) return &it->second;
  }
  return nullptr;
}

Json& Json::push(Json item) {
  _items.push_back(std::move(item));
  return *this;
}

Json& Json::set(std::string name, Json value) {
  for (auto& [n, v] : _members) {
    if (n == name) {
      v = std::move(value);
      return *this;
    }
  }
  _members.emplace_back(std::move(name), std::move(value));
  return *this;
}

namespace {

void put_utf8(std::string& out, std::uint32_t c) {
  if (c < 0x80) {
    out += static_cast<char>(c);
  } else if (c < 0x800) {
    out += static_cast<char>(0xc0 | (c >> 6));
    out += static_cast<char>(0x80 | (c & 0x3f));
  } else if (c < 0x10000) {
    out += static_cast<char>(0xe0 | (c >> 12));
    out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
    out += static_cast<char>(0x80 | (c & 0x3f));
  } else {
    out += static_cast<char>(0xf0 | (c >> 18));
    out += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
    out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
    out += static_cast<char>(0x80 | (c & 0x3f));
  }
}

constexpr std::uint32_t kReplacement = 0xfffd;

// The length of the valid UTF-8 character at the start of `s`, or 0 when it does not start one;
// a byte that starts no character is replaced alone, as is each maximal part of a cut sequence.
std::size_t utf8_length(std::string_view s, std::size_t& valid_prefix) {
  const auto b = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
  const unsigned char lead = b(0);
  valid_prefix = 1;
  std::size_t length = 0;
  unsigned char low = 0x80, high = 0xbf;
  if (lead < 0x80) return 1;
  if (lead >= 0xc2 && lead <= 0xdf) {
    length = 2;
  } else if (lead >= 0xe0 && lead <= 0xef) {
    length = 3;
    if (lead == 0xe0) low = 0xa0;
    if (lead == 0xed) high = 0x9f;
  } else if (lead >= 0xf0 && lead <= 0xf4) {
    length = 4;
    if (lead == 0xf0) low = 0x90;
    if (lead == 0xf4) high = 0x8f;
  } else {
    return 0;
  }
  for (std::size_t i = 1; i < length; ++i) {
    if (i >= s.size()) return 0;
    const unsigned char c = b(i);
    if (i == 1 ? (c < low || c > high) : (c < 0x80 || c > 0xbf)) return 0;
    valid_prefix = i + 1;
  }
  return length;
}

void write_string(std::string& out, std::string_view s) {
  static constexpr char kHex[] = "0123456789abcdef";
  out += '"';
  while (!s.empty()) {
    const unsigned char c = static_cast<unsigned char>(s[0]);
    if (c < 0x80) {
      switch (c) {
        case '"':
          out += "\\\"";
          break;
        case '\\':
          out += "\\\\";
          break;
        case '\n':
          out += "\\n";
          break;
        case '\r':
          out += "\\r";
          break;
        case '\t':
          out += "\\t";
          break;
        case '\b':
          out += "\\b";
          break;
        case '\f':
          out += "\\f";
          break;
        default:
          if (c < 0x20) {
            out += "\\u00";
            out += kHex[c >> 4];
            out += kHex[c & 0xf];
          } else {
            out += static_cast<char>(c);
          }
      }
      s.remove_prefix(1);
      continue;
    }
    std::size_t prefix = 1;
    const std::size_t length = utf8_length(s, prefix);
    if (length == 0) {
      put_utf8(out, kReplacement);
      s.remove_prefix(prefix);
    } else {
      out.append(s.substr(0, length));
      s.remove_prefix(length);
    }
  }
  out += '"';
}

void write_value(std::string& out, const Json& value) {
  switch (value.type()) {
    case Json::Type::null:
      out += "null";
      break;
    case Json::Type::boolean:
      out += value.as_bool() ? "true" : "false";
      break;
    case Json::Type::number:
      out += value.text();
      break;
    case Json::Type::string:
      write_string(out, value.text());
      break;
    case Json::Type::array: {
      out += '[';
      bool first = true;
      for (const Json& item : value.items()) {
        if (!first) out += ',';
        first = false;
        write_value(out, item);
      }
      out += ']';
      break;
    }
    case Json::Type::object: {
      out += '{';
      bool first = true;
      for (const auto& [name, member] : value.members()) {
        if (!first) out += ',';
        first = false;
        write_string(out, name);
        out += ':';
        write_value(out, member);
      }
      out += '}';
      break;
    }
  }
}

// As JSON.stringify(value, null, 2) writes it: an empty list or object on one line.
void write_indented(std::string& out, const Json& value, std::size_t depth) {
  const auto newline = [&](std::size_t level) {
    out += '\n';
    out.append(level * 2, ' ');
  };
  if (value.is_array() && !value.items().empty()) {
    out += '[';
    bool first = true;
    for (const Json& item : value.items()) {
      if (!first) out += ',';
      first = false;
      newline(depth + 1);
      write_indented(out, item, depth + 1);
    }
    newline(depth);
    out += ']';
  } else if (value.is_object() && !value.members().empty()) {
    out += '{';
    bool first = true;
    for (const auto& [name, member] : value.members()) {
      if (!first) out += ',';
      first = false;
      newline(depth + 1);
      write_string(out, name);
      out += ": ";
      write_indented(out, member, depth + 1);
    }
    newline(depth);
    out += '}';
  } else {
    write_value(out, value);
  }
}

}  // namespace

// Recursive descent, its depth bounded by max_json_depth.
class JsonParser {
 public:
  explicit JsonParser(std::string_view text) : _text(text) {}

  std::optional<Json> document(std::string& error) {
    Json value;
    skip_space();
    if (!parse_value(value, 0)) {
      error = _error + " at byte " + std::to_string(_at);
      return std::nullopt;
    }
    skip_space();
    if (_at != _text.size()) {
      error = "more after the value at byte " + std::to_string(_at);
      return std::nullopt;
    }
    return value;
  }

 private:
  std::string_view _text;
  std::size_t _at = 0;
  std::string _error;

  bool fail(const char* why) {
    _error = why;
    return false;
  }
  bool more() const { return _at < _text.size(); }
  char peek() const { return _text[_at]; }
  void skip_space() {
    while (more() && (peek() == ' ' || peek() == '\t' || peek() == '\n' || peek() == '\r')) ++_at;
  }
  bool word(std::string_view w) {
    if (_text.substr(_at, w.size()) != w) return fail("not a value");
    _at += w.size();
    return true;
  }

  bool parse_value(Json& out, std::size_t depth) {
    if (!more()) return fail("the text ends where a value should be");
    switch (peek()) {
      case '{':
        return parse_object(out, depth + 1);
      case '[':
        return parse_array(out, depth + 1);
      case '"':
        out._type = Json::Type::string;
        return parse_string(out._text);
      case 't':
        out = Json::boolean(true);
        return word("true");
      case 'f':
        out = Json::boolean(false);
        return word("false");
      case 'n':
        out = Json();
        return word("null");
      default:
        return parse_number(out);
    }
  }

  bool parse_object(Json& out, std::size_t depth) {
    if (depth > max_json_depth) return fail("nested too deeply");
    out._type = Json::Type::object;
    ++_at;
    skip_space();
    if (more() && peek() == '}') {
      ++_at;
      return true;
    }
    for (;;) {
      skip_space();
      if (!more() || peek() != '"') return fail("a member's name should be a string");
      std::string name;
      if (!parse_string(name)) return false;
      skip_space();
      if (!more() || peek() != ':') return fail("a member's name should be followed by ':'");
      ++_at;
      skip_space();
      Json value;
      if (!parse_value(value, depth)) return false;
      out._members.emplace_back(std::move(name), std::move(value));
      skip_space();
      if (!more()) return fail("an object is not closed");
      if (peek() == '}') {
        ++_at;
        return true;
      }
      if (peek() != ',') return fail("members should be separated by ','");
      ++_at;
    }
  }

  bool parse_array(Json& out, std::size_t depth) {
    if (depth > max_json_depth) return fail("nested too deeply");
    out._type = Json::Type::array;
    ++_at;
    skip_space();
    if (more() && peek() == ']') {
      ++_at;
      return true;
    }
    for (;;) {
      skip_space();
      Json value;
      if (!parse_value(value, depth)) return false;
      out._items.push_back(std::move(value));
      skip_space();
      if (!more()) return fail("an array is not closed");
      if (peek() == ']') {
        ++_at;
        return true;
      }
      if (peek() != ',') return fail("items should be separated by ','");
      ++_at;
    }
  }

  bool digits() {
    const std::size_t start = _at;
    while (more() && peek() >= '0' && peek() <= '9') ++_at;
    return _at > start;
  }

  bool parse_number(Json& out) {
    const std::size_t start = _at;
    if (more() && peek() == '-') ++_at;
    if (!more() || peek() < '0' || peek() > '9') return fail("not a value");
    if (peek() == '0') {
      ++_at;
    } else {
      digits();
    }
    if (more() && peek() == '.') {
      ++_at;
      if (!digits()) return fail("a fraction needs digits");
    }
    if (more() && (peek() == 'e' || peek() == 'E')) {
      ++_at;
      if (more() && (peek() == '+' || peek() == '-')) ++_at;
      if (!digits()) return fail("an exponent needs digits");
    }
    out._type = Json::Type::number;
    out._text = std::string(_text.substr(start, _at - start));
    return true;
  }

  bool hex4(std::uint32_t& out) {
    if (_text.size() - _at < 4) return fail("a \\u escape needs four hex digits");
    out = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = _text[_at++];
      out <<= 4;
      if (c >= '0' && c <= '9') {
        out |= static_cast<std::uint32_t>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        out |= static_cast<std::uint32_t>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        out |= static_cast<std::uint32_t>(c - 'A' + 10);
      } else {
        return fail("a \\u escape needs four hex digits");
      }
    }
    return true;
  }

  bool parse_string(std::string& out) {
    ++_at;  // the opening quote
    for (;;) {
      if (!more()) return fail("a string is not closed");
      const unsigned char c = static_cast<unsigned char>(_text[_at]);
      if (c == '"') {
        ++_at;
        return true;
      }
      if (c < 0x20) return fail("a control character in a string");
      if (c != '\\') {
        out += static_cast<char>(c);
        ++_at;
        continue;
      }
      ++_at;
      if (!more()) return fail("a string is not closed");
      const char e = _text[_at++];
      switch (e) {
        case '"':
          out += '"';
          break;
        case '\\':
          out += '\\';
          break;
        case '/':
          out += '/';
          break;
        case 'b':
          out += '\b';
          break;
        case 'f':
          out += '\f';
          break;
        case 'n':
          out += '\n';
          break;
        case 'r':
          out += '\r';
          break;
        case 't':
          out += '\t';
          break;
        case 'u': {
          std::uint32_t unit = 0;
          if (!hex4(unit)) return false;
          if (unit >= 0xd800 && unit <= 0xdbff && _text.substr(_at, 2) == "\\u") {
            const std::size_t back = _at;
            _at += 2;
            std::uint32_t low = 0;
            if (!hex4(low)) return false;
            if (low >= 0xdc00 && low <= 0xdfff) {
              put_utf8(out, 0x10000 + ((unit - 0xd800) << 10) + (low - 0xdc00));
              break;
            }
            _at = back;  // not its other half: read it on its own
          }
          put_utf8(out, unit >= 0xd800 && unit <= 0xdfff ? kReplacement : unit);
          break;
        }
        default:
          return fail("an unknown escape in a string");
      }
    }
  }
};

std::optional<Json> parse_json(std::string_view text, std::string& error) { return JsonParser(text).document(error); }

std::string write_json(const Json& value) {
  std::string out;
  write_value(out, value);
  return out;
}

std::string write_json_indented(const Json& value) {
  std::string out;
  write_indented(out, value, 0);
  return out;
}

}  // namespace argus::mcp

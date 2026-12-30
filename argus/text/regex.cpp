//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/regex.h"

#include <algorithm>
#include <array>

namespace argus::text {

namespace {

using Ranges = std::vector<RuneRange>;
using Kind = Regex::Kind;

void normalise(Ranges& ranges) {
  std::sort(ranges.begin(), ranges.end(), [](RuneRange a, RuneRange b) { return a.lo < b.lo || (a.lo == b.lo && a.hi < b.hi); });
  Ranges out;
  for (const RuneRange r : ranges) {
    if (!out.empty() && r.lo <= out.back().hi + 1) {
      out.back().hi = std::max(out.back().hi, r.hi);
    } else {
      out.push_back(r);
    }
  }
  ranges = std::move(out);
}

Ranges complement(const Ranges& ranges) {
  Ranges out;
  char32_t next = 0;
  for (const RuneRange r : ranges) {
    if (r.lo > next) out.push_back({next, r.lo - 1});
    next = r.hi + 1;
  }
  if (next < rune_limit) out.push_back({next, rune_limit - 1});
  return out;
}

void add_other_case(Ranges& ranges) {
  const std::size_t n = ranges.size();
  for (std::size_t i = 0; i < n; ++i) {
    const RuneRange r = ranges[i];
    const char32_t lo = std::max<char32_t>(r.lo, 'a');
    const char32_t hi = std::min<char32_t>(r.hi, 'z');
    if (lo <= hi) ranges.push_back({lo - 32, hi - 32});
    const char32_t ulo = std::max<char32_t>(r.lo, 'A');
    const char32_t uhi = std::min<char32_t>(r.hi, 'Z');
    if (ulo <= uhi) ranges.push_back({ulo + 32, uhi + 32});
  }
  normalise(ranges);
}

Ranges dot() { return complement({{'\n', '\n'}}); }
Ranges digit() { return {{'0', '9'}}; }
Ranges word() { return {{'0', '9'}, {'A', 'Z'}, {'_', '_'}, {'a', 'z'}}; }
Ranges space() { return {{'\t', '\r'}, {' ', ' '}}; }

bool posix_class(std::string_view name, Ranges& out) {
  struct Named {
    std::string_view name;
    std::initializer_list<RuneRange> ranges;
  };
  const Named table[] = {
      {"alpha", {{'A', 'Z'}, {'a', 'z'}}},
      {"digit", {{'0', '9'}}},
      {"alnum", {{'0', '9'}, {'A', 'Z'}, {'a', 'z'}}},
      {"upper", {{'A', 'Z'}}},
      {"lower", {{'a', 'z'}}},
      {"space", {{'\t', '\r'}, {' ', ' '}}},
      {"blank", {{'\t', '\t'}, {' ', ' '}}},
      {"punct", {{'!', '/'}, {':', '@'}, {'[', '`'}, {'{', '~'}}},
      {"xdigit", {{'0', '9'}, {'A', 'F'}, {'a', 'f'}}},
      {"word", {{'0', '9'}, {'A', 'Z'}, {'_', '_'}, {'a', 'z'}}},
      {"cntrl", {{0, 0x1f}, {0x7f, 0x7f}}},
      {"print", {{' ', '~'}}},
      {"graph", {{'!', '~'}}},
      {"ascii", {{0, 0x7f}}},
  };
  for (const Named& n : table) {
    if (n.name == name) {
      out.insert(out.end(), n.ranges.begin(), n.ranges.end());
      return true;
    }
  }
  return false;
}

int hex_value(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool is_alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

class Parser {
 public:
  Parser(std::string_view pattern, bool fold) : _p(pattern), _fold(fold) {}

  std::optional<Regex> run(std::string& error) {
    Regex result = alternation();
    if (!_failed && _pos < _p.size()) fail("unexpected )", _pos);
    if (_failed) {
      error = _error;
      return std::nullopt;
    }
    return result;
  }

 private:
  void fail(const std::string& what, std::size_t at) {
    if (_failed) return;
    _failed = true;
    _error = what + " at byte " + std::to_string(at);
  }
  bool peek(char c) const { return _pos < _p.size() && _p[_pos] == c; }

  Regex runes(Ranges ranges) const {
    if (_fold) {
      add_other_case(ranges);
    } else {
      normalise(ranges);
    }
    Regex r;
    r.kind = Kind::runes;
    r.ranges = std::move(ranges);
    return r;
  }
  Regex literal(char32_t rune) const { return runes({{rune, rune}}); }
  static Regex assertion(Kind kind) {
    Regex r;
    r.kind = kind;
    return r;
  }

  Regex alternation() {
    std::vector<Regex> branches;
    branches.push_back(concat());
    while (!_failed && peek('|')) {
      ++_pos;
      branches.push_back(concat());
    }
    if (branches.size() == 1) return std::move(branches[0]);
    Regex r;
    r.kind = Kind::alternate;
    r.children = std::move(branches);
    return r;
  }

  Regex concat() {
    std::vector<Regex> parts;
    while (!_failed && _pos < _p.size() && _p[_pos] != '|' && _p[_pos] != ')') piece(parts);
    if (parts.empty()) return Regex{};
    if (parts.size() == 1) return std::move(parts[0]);
    Regex r;
    r.kind = Kind::concat;
    r.children = std::move(parts);
    return r;
  }

  void piece(std::vector<Regex>& parts) {
    std::optional<Regex> atom = this->atom();
    bool repeated = false;
    while (!_failed && _pos < _p.size()) {
      const std::size_t at = _pos;
      int min = 0;
      int max = 0;
      if (!quantifier(min, max)) break;
      if (_failed) return;
      if (!atom) return fail("nothing to repeat", at);
      if (repeated) return fail("repetition of a repetition", at);
      if (peek('?')) ++_pos;  // lazy: the same lines match
      Regex r;
      r.kind = Kind::repeat;
      r.min = min;
      r.max = max;
      r.children.push_back(std::move(*atom));
      atom = std::move(r);
      repeated = true;
    }
    if (!_failed && atom) parts.push_back(std::move(*atom));
  }

  // The syntax {n}, {n,} or {n,m} at `at`, without judging the counts.
  bool braces(std::size_t at, int& min, int& max, std::size_t& end) const {
    std::size_t i = at + 1;
    const auto number = [&](int& out) {
      const std::size_t start = i;
      long value = 0;
      while (i < _p.size() && _p[i] >= '0' && _p[i] <= '9') {
        if (value <= max_count) value = value * 10 + (_p[i] - '0');
        ++i;
      }
      out = static_cast<int>(std::min<long>(value, max_count + 1));
      return i > start;
    };
    if (!number(min)) return false;
    max = min;
    if (i < _p.size() && _p[i] == ',') {
      ++i;
      if (!number(max)) max = -1;
    }
    if (i >= _p.size() || _p[i] != '}') return false;
    end = i + 1;
    return true;
  }

  bool quantifier(int& min, int& max) {
    const std::size_t at = _pos;
    switch (_p[_pos]) {
      case '*':
        min = 0, max = -1;
        break;
      case '+':
        min = 1, max = -1;
        break;
      case '?':
        min = 0, max = 1;
        break;
      case '{': {
        std::size_t end = 0;
        if (!braces(at, min, max, end)) return false;
        if (min > max_count || max > max_count) {
          fail("repetition count above " + std::to_string(max_count), at);
        } else if (max >= 0 && max < min) {
          fail("bad repetition " + std::string(_p.substr(at, end - at)), at);
        }
        _pos = end;
        return true;
      }
      default:
        return false;
    }
    ++_pos;
    return true;
  }

  std::optional<Regex> atom() {
    const std::size_t at = _pos;
    switch (_p[_pos]) {
      case '(':
        return group();
      case '[':
        return char_class();
      case '.':
        ++_pos;
        return runes(dot());
      case '^':
        ++_pos;
        return assertion(Kind::line_start);
      case '$':
        ++_pos;
        return assertion(Kind::line_end);
      case '\\':
        return escape();
      case '*':
      case '+':
      case '?':
        fail("nothing to repeat", at);
        return std::nullopt;
      case '{': {
        int min = 0;
        int max = 0;
        std::size_t end = 0;
        if (braces(at, min, max, end)) {
          fail("nothing to repeat", at);
          return std::nullopt;
        }
        ++_pos;
        return literal('{');
      }
      default: {
        std::size_t length = 0;
        const char32_t rune = decode_rune(_p, _pos, length);
        _pos += length;
        return literal(rune);
      }
    }
  }

  std::optional<Regex> group() {
    const std::size_t at = _pos++;
    if (++_depth > max_nesting) {
      fail("nesting deeper than " + std::to_string(max_nesting), at);
      return std::nullopt;
    }
    const bool saved = _fold;
    if (peek('?')) {
      ++_pos;
      const std::string_view rest = _p.substr(_pos);
      if (rest.starts_with("=") || rest.starts_with("!") || rest.starts_with("<=") || rest.starts_with("<!")) {
        fail("look-around is not supported", at);
        return std::nullopt;
      }
      if (peek(':')) {
        ++_pos;
      } else if (rest.starts_with("P<") || rest.starts_with("<")) {
        const std::size_t close = _p.find('>', _pos);
        const std::size_t name = _pos + (rest[0] == 'P' ? 2 : 1);
        if (close == std::string_view::npos || close == name ||
            !std::all_of(_p.begin() + static_cast<std::ptrdiff_t>(name), _p.begin() + static_cast<std::ptrdiff_t>(close),
                         [](char c) { return is_alnum(c) || c == '_'; })) {
          fail("bad group name", at);
          return std::nullopt;
        }
        _pos = close + 1;
      } else {
        bool on = true;
        while (true) {
          if (_pos >= _p.size()) {
            fail("missing )", _pos);
            return std::nullopt;
          }
          const char c = _p[_pos];
          if (c == 'i') {
            _fold = on;
          } else if (c == '-' && on) {
            on = false;
          } else if (c == ':') {
            ++_pos;
            break;
          } else if (c == ')') {
            ++_pos;
            --_depth;
            return std::nullopt;  // the flags last to the end of the enclosing group
          } else {
            std::size_t length = 0;
            decode_rune(_p, _pos, length);
            fail("unknown flag " + std::string(_p.substr(_pos, length)), _pos);
            return std::nullopt;
          }
          ++_pos;
        }
      }
    }
    Regex inner = alternation();
    if (_failed) return std::nullopt;
    if (!peek(')')) {
      fail("missing )", _pos);
      return std::nullopt;
    }
    ++_pos;
    --_depth;
    _fold = saved;
    return inner;
  }

  // A class escape (\d \w \s and their negations) adds to `ranges`; any other escape is one rune.
  bool class_escape(char c, Ranges& ranges) const {
    switch (c) {
      case 'd':
        ranges = digit();
        return true;
      case 'D':
        ranges = complement(digit());
        return true;
      case 'w':
        ranges = word();
        return true;
      case 'W':
        ranges = complement(word());
        return true;
      case 's':
        ranges = space();
        return true;
      case 'S':
        ranges = complement(space());
        return true;
      default:
        return false;
    }
  }

  // The rune of the escape whose letter is at _pos - 1, reading on for \x.
  bool escaped_rune(char c, std::size_t at, char32_t& rune) {
    switch (c) {
      case 'n':
        rune = '\n';
        return true;
      case 't':
        rune = '\t';
        return true;
      case 'r':
        rune = '\r';
        return true;
      case 'f':
        rune = '\f';
        return true;
      case 'v':
        rune = '\v';
        return true;
      case 'a':
        rune = '\a';
        return true;
      case 'x': {
        char32_t value = 0;
        if (peek('{')) {
          std::size_t i = _pos + 1;
          int digits = 0;
          while (i < _p.size() && hex_value(_p[i]) >= 0 && digits < 7) value = value * 16 + static_cast<char32_t>(hex_value(_p[i++])), ++digits;
          if (digits == 0 || i >= _p.size() || _p[i] != '}' || value > 0x10FFFF) {
            fail("bad \\x escape", at);
            return false;
          }
          _pos = i + 1;
        } else {
          if (_pos + 2 > _p.size() || hex_value(_p[_pos]) < 0 || hex_value(_p[_pos + 1]) < 0) {
            fail("bad \\x escape", at);
            return false;
          }
          value = static_cast<char32_t>(hex_value(_p[_pos]) * 16 + hex_value(_p[_pos + 1]));
          _pos += 2;
        }
        rune = value;
        return true;
      }
      default:
        break;
    }
    if (static_cast<unsigned char>(c) < 0x80 && c > ' ' && c < 0x7f && !is_alnum(c)) {
      rune = static_cast<char32_t>(c);
      return true;
    }
    std::size_t length = 0;
    decode_rune(_p, _pos - 1, length);
    fail("unknown escape \\" + std::string(_p.substr(_pos - 1, length)), at);
    return false;
  }

  std::optional<Regex> escape() {
    const std::size_t at = _pos;
    if (_pos + 1 >= _p.size()) {
      fail("trailing \\", at);
      return std::nullopt;
    }
    const char c = _p[_pos + 1];
    _pos += 2;
    switch (c) {
      case 'b':
        return assertion(Kind::word_boundary);
      case 'B':
        return assertion(Kind::not_word_boundary);
      case 'A':
        return assertion(Kind::line_start);
      case 'z':
        return assertion(Kind::line_end);
      default:
        break;
    }
    if (c >= '1' && c <= '9') {
      fail("back-references are not supported", at);
      return std::nullopt;
    }
    Ranges ranges;
    if (class_escape(c, ranges)) return runes(std::move(ranges));
    char32_t rune = 0;
    if (!escaped_rune(c, at, rune)) return std::nullopt;
    return literal(rune);
  }

  // One member of a class: a rune (single) or the ranges of a class escape (not single).
  bool class_member(Ranges& ranges, char32_t& rune, bool& single) {
    const std::size_t at = _pos;
    if (_p[_pos] == '\\') {
      if (_pos + 1 >= _p.size()) {
        fail("missing ]", at);
        return false;
      }
      const char c = _p[_pos + 1];
      _pos += 2;
      Ranges escaped;
      if (class_escape(c, escaped)) {
        ranges.insert(ranges.end(), escaped.begin(), escaped.end());
        single = false;
        return true;
      }
      single = true;
      return escaped_rune(c, at, rune);
    }
    std::size_t length = 0;
    rune = decode_rune(_p, _pos, length);
    _pos += length;
    single = true;
    return true;
  }

  std::optional<Regex> char_class() {
    const std::size_t at = _pos++;
    const bool negate = peek('^');
    if (negate) ++_pos;
    Ranges ranges;
    bool first = true;
    while (true) {
      if (_pos >= _p.size()) {
        fail("missing ]", at);
        return std::nullopt;
      }
      if (_p[_pos] == ']' && !first) {
        ++_pos;
        break;
      }
      first = false;
      const std::size_t member = _pos;
      if (_p.substr(_pos, 2) == "[:") {
        const std::size_t end = _p.find(":]", _pos + 2);
        if (end != std::string_view::npos) {
          const std::string_view name = _p.substr(_pos + 2, end - _pos - 2);
          if (!posix_class(name, ranges)) {
            fail("unknown class [:" + std::string(name) + ":]", member);
            return std::nullopt;
          }
          _pos = end + 2;
          continue;
        }
      }
      char32_t lo = 0;
      bool single = false;
      if (!class_member(ranges, lo, single)) return std::nullopt;
      if (!single) continue;
      if (peek('-') && _pos + 1 < _p.size() && _p[_pos + 1] != ']') {
        ++_pos;
        char32_t hi = 0;
        Ranges ignored;
        if (!class_member(ignored, hi, single)) return std::nullopt;
        if (!single || hi < lo) {
          fail("bad range " + std::string(_p.substr(member, _pos - member)), member);
          return std::nullopt;
        }
        ranges.push_back({lo, hi});
      } else {
        ranges.push_back({lo, lo});
      }
    }
    Regex r = runes(std::move(ranges));
    if (negate) r.ranges = complement(r.ranges);
    return r;
  }

  std::string_view _p;
  std::size_t _pos = 0;
  bool _fold;
  int _depth = 0;
  bool _failed = false;
  std::string _error;
};

std::string hex(char32_t value) {
  constexpr char digits[] = "0123456789abcdef";
  std::string out;
  do {
    out.insert(out.begin(), digits[value % 16]);
    value /= 16;
  } while (value != 0);
  return out;
}

std::string rune_text(char32_t rune, bool in_class) {
  if (rune > 0x20 && rune < 0x7f) {
    const char c = static_cast<char>(rune);
    const std::string_view special = in_class ? "]\\-^" : ".()[]|*+?^$\\";
    if (special.find(c) != std::string_view::npos) return std::string("\\") + c;
    return std::string(1, c);
  }
  return "\\x{" + hex(rune) + "}";
}

std::string members(const Ranges& ranges) {
  std::string out;
  for (const RuneRange r : ranges) {
    out += rune_text(r.lo, true);
    if (r.hi > r.lo) out += "-" + rune_text(r.hi, true);
  }
  return out;
}

}  // namespace

char32_t decode_rune(std::string_view bytes, std::size_t at, std::size_t& length) {
  const auto c = static_cast<unsigned char>(bytes[at]);
  length = 1;
  if (c < 0x80) return c;
  std::size_t n = 0;
  char32_t rune = 0;
  if ((c & 0xE0) == 0xC0) {
    n = 2, rune = c & 0x1F;
  } else if ((c & 0xF0) == 0xE0) {
    n = 3, rune = c & 0x0F;
  } else if ((c & 0xF8) == 0xF0) {
    n = 4, rune = c & 0x07;
  } else {
    return raw_byte_base + c;
  }
  if (at + n > bytes.size()) return raw_byte_base + c;
  for (std::size_t i = 1; i < n; ++i) {
    const auto d = static_cast<unsigned char>(bytes[at + i]);
    if ((d & 0xC0) != 0x80) return raw_byte_base + c;
    rune = (rune << 6) | (d & 0x3F);
  }
  constexpr std::array<char32_t, 5> least = {0, 0, 0x80, 0x800, 0x10000};
  if (rune < least[n] || rune > 0x10FFFF || (rune >= 0xD800 && rune <= 0xDFFF)) return raw_byte_base + c;
  length = n;
  return rune;
}

std::optional<Regex> parse_regex(std::string_view pattern, const ParseOptions& options, std::string& error) {
  if (pattern.size() > max_pattern_bytes) {
    error = "pattern longer than " + std::to_string(max_pattern_bytes) + " bytes";
    return std::nullopt;
  }
  if (!options.literal) return Parser(pattern, options.ignore_case).run(error);
  std::vector<Regex> parts;
  for (std::size_t i = 0; i < pattern.size();) {
    std::size_t length = 0;
    const char32_t rune = decode_rune(pattern, i, length);
    i += length;
    Ranges ranges{{rune, rune}};
    if (options.ignore_case) add_other_case(ranges);
    Regex r;
    r.kind = Kind::runes;
    r.ranges = std::move(ranges);
    parts.push_back(std::move(r));
  }
  if (parts.empty()) return Regex{};
  if (parts.size() == 1) return std::move(parts[0]);
  Regex r;
  r.kind = Kind::concat;
  r.children = std::move(parts);
  return r;
}

std::string describe(const Regex& regex) {
  const auto join = [&](const char* name) {
    std::string out = std::string(name) + "(";
    for (std::size_t i = 0; i < regex.children.size(); ++i) out += (i == 0 ? "" : " ") + describe(regex.children[i]);
    return out + ")";
  };
  switch (regex.kind) {
    case Kind::empty:
      return "empty";
    case Kind::runes: {
      const Ranges& r = regex.ranges;
      if (r == dot()) return ".";
      if (r.size() == 1 && r[0].lo == r[0].hi) {
        if (r[0].lo > 0x20 && r[0].lo < 0x7f) return rune_text(r[0].lo, false);
        return "[" + rune_text(r[0].lo, true) + "]";
      }
      if (!r.empty() && r.front().lo == 0 && r.back().hi == rune_limit - 1) return "[^" + members(complement(r)) + "]";
      return "[" + members(r) + "]";
    }
    case Kind::concat:
      return join("cat");
    case Kind::alternate:
      return join("alt");
    case Kind::repeat:
      return "rep{" + std::to_string(regex.min) + "," + (regex.max < 0 ? "" : std::to_string(regex.max)) + "}(" + describe(regex.children[0]) + ")";
    case Kind::line_start:
      return "^";
    case Kind::line_end:
      return "$";
    case Kind::word_boundary:
      return "\\b";
    case Kind::not_word_boundary:
      return "\\B";
  }
  return "?";
}

std::string encode_rune(char32_t rune) {
  std::string out;
  if (rune >= raw_byte_base) {
    out.push_back(static_cast<char>(rune - raw_byte_base));
  } else if (rune < 0x80) {
    out.push_back(static_cast<char>(rune));
  } else if (rune < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (rune >> 6)));
    out.push_back(static_cast<char>(0x80 | (rune & 0x3F)));
  } else if (rune < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (rune >> 12)));
    out.push_back(static_cast<char>(0x80 | ((rune >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (rune & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (rune >> 18)));
    out.push_back(static_cast<char>(0x80 | ((rune >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((rune >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (rune & 0x3F)));
  }
  return out;
}

}  // namespace argus::text

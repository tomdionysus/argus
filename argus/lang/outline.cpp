//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/lang/outline.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "argus/core/text.h"
#include "argus/lang/parser.h"

namespace argus::lang {
namespace {

using core::Span;
using core::Symbol;
using core::SymbolKind;

constexpr std::size_t max_heading_text = 1000;  // a setext paragraph is not gathered past this

std::uint32_t line_count(std::string_view text) {
  std::uint32_t n = 0;
  for (const char c : text) n += c == '\n';
  return n + (!text.empty() && text.back() != '\n');
}

bool blank(std::string_view line) { return core::trim(line).empty(); }

std::string_view rtrim(std::string_view s) {
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}

std::int32_t add(core::Structure& out, SymbolKind kind, std::string_view name, std::string signature, Span span, std::int32_t parent) {
  Symbol s;
  s.kind = kind;
  s.name = std::string(name);
  s.qualified = s.name;
  s.signature = core::clip(signature, max_signature);
  s.span = span;
  s.parent = parent;
  out.symbols.push_back(std::move(s));
  return static_cast<std::int32_t>(out.symbols.size() - 1);
}

// ---- Markdown

// The run of one character opening a fence, ``` or ~~~ and longer; 0 when the line opens none.
std::size_t fence_opening(std::string_view body, char& fence) {
  if (body.empty() || (body[0] != '`' && body[0] != '~')) return 0;
  std::size_t n = 0;
  while (n < body.size() && body[n] == body[0]) ++n;
  if (n < 3) return 0;
  // A backtick fence's info string holds no backtick, or the line is inline code.
  if (body[0] == '`' && body.substr(n).find('`') != std::string_view::npos) return 0;
  fence = body[0];
  return n;
}

bool fence_closes(std::string_view body, char fence, std::size_t length) {
  std::size_t n = 0;
  while (n < body.size() && body[n] == fence) ++n;
  return n >= length && blank(body.substr(n));
}

// A setext underline: one or more '=' (level 1) or '-' (level 2), then only spaces.
int setext_level(std::string_view body) {
  body = rtrim(body);
  if (body.empty() || (body[0] != '=' && body[0] != '-')) return 0;
  for (const char c : body) {
    if (c != body[0]) return 0;
  }
  return body[0] == '=' ? 1 : 2;
}

bool thematic_break(std::string_view body) {
  if (body.empty() || (body[0] != '-' && body[0] != '*' && body[0] != '_')) return false;
  std::size_t marks = 0;
  for (const char c : rtrim(body)) {
    if (c == body[0]) {
      ++marks;
    } else if (c != ' ' && c != '\t') {
      return false;
    }
  }
  return marks >= 3;
}

// A line that starts a block other than a paragraph, which a setext underline cannot follow.
bool starts_other_block(std::string_view body) {
  if (thematic_break(body) || body[0] == '>' || body[0] == '<' || body[0] == '|') return true;
  const auto spaced = [&](std::size_t at) { return at >= body.size() || body[at] == ' ' || body[at] == '\t'; };
  if ((body[0] == '-' || body[0] == '*' || body[0] == '+') && spaced(1)) return true;
  std::size_t digits = 0;
  while (digits < body.size() && digits < 10 && body[digits] >= '0' && body[digits] <= '9') ++digits;
  return digits > 0 && digits < 10 && digits < body.size() && (body[digits] == '.' || body[digits] == ')') && spaced(digits + 1);
}

// An ATX heading's level and text, or level 0.
int atx_heading(std::string_view body, std::string_view& text) {
  std::size_t level = 0;
  while (level < body.size() && body[level] == '#') ++level;
  if (level == 0 || level > 6 || (level < body.size() && body[level] != ' ' && body[level] != '\t')) return 0;
  text = rtrim(body.substr(level));
  // A closing run of '#' counts only after a space, or as the whole text.
  std::size_t end = text.size();
  while (end > 0 && text[end - 1] == '#') --end;
  if (end == 0 || text[end - 1] == ' ' || text[end - 1] == '\t') text = text.substr(0, end);
  text = core::trim(text);
  return static_cast<int>(level);
}

class Markdown {
 public:
  Markdown(std::string_view source, core::Structure& out) : _source(source), _out(out), _starts(core::line_starts(source)), _lines(line_count(source)) {}

  void read() {
    std::uint32_t n = front_matter_end() + 1;
    char fence = 0;
    std::size_t fence_length = 0;
    std::uint32_t paragraph = 0;  // the first line of the open paragraph, or 0
    std::string paragraph_text;
    for (; n <= _lines; ++n) {
      const std::string_view raw = rtrim(line(n));
      std::size_t indent = 0;
      while (indent < raw.size() && raw[indent] == ' ') ++indent;
      const std::string_view body = raw.substr(indent);
      if (fence_length > 0) {
        if (indent < 4 && fence_closes(body, fence, fence_length)) fence_length = 0;
        continue;
      }
      if (body.empty()) {
        paragraph = 0;
        continue;
      }
      if (indent < 4) {
        std::string_view text;
        if ((fence_length = fence_opening(body, fence)) > 0) {
          paragraph = 0;
          continue;
        }
        if (const int level = atx_heading(body, text)) {
          if (!text.empty()) heading(level, text, n);
          paragraph = 0;
          continue;
        }
        if (paragraph > 0) {
          if (const int level = setext_level(body)) {
            heading(level, core::trim(paragraph_text), paragraph);
            paragraph = 0;
            continue;
          }
        }
        if (starts_other_block(body)) {
          paragraph = 0;
          continue;
        }
      } else if (paragraph == 0) {
        continue;  // indented code
      }
      if (paragraph == 0) {
        paragraph = n;
        paragraph_text.clear();
      }
      if (paragraph_text.size() < max_heading_text) {
        if (!paragraph_text.empty()) paragraph_text += ' ';
        paragraph_text += core::trim(body);
      }
    }
    while (!_open.empty()) close_last(_lines);
  }

 private:
  struct Open {
    std::int32_t index;
    int level;
  };

  std::string_view line(std::uint32_t n) const { return core::line_at(_source, _starts, n); }

  // The last line of YAML front matter opening the file, or 0.
  std::uint32_t front_matter_end() const {
    if (_lines < 2 || rtrim(line(1)) != "---") return 0;
    for (std::uint32_t n = 2; n <= _lines; ++n) {
      const std::string_view l = rtrim(line(n));
      if (l == "---" || l == "...") return n;
    }
    return 0;
  }

  void heading(int level, std::string_view text, std::uint32_t first) {
    while (!_open.empty() && _open.back().level >= level) close_last(first - 1);
    const std::int32_t parent = _open.empty() ? -1 : _open.back().index;
    const std::int32_t index =
        add(_out, SymbolKind::heading, text, std::string(static_cast<std::size_t>(level), '#') + " " + std::string(text), {first, first}, parent);
    _open.push_back({index, level});
  }

  void close_last(std::uint32_t last) {
    Symbol& s = _out.symbols[static_cast<std::size_t>(_open.back().index)];
    while (last > s.span.first_line && blank(line(last))) --last;
    s.span.last_line = std::max(last, s.span.first_line);
    _open.pop_back();
  }

  std::string_view _source;
  core::Structure& _out;
  std::vector<std::uint32_t> _starts;
  std::uint32_t _lines;
  std::vector<Open> _open;  // at most six deep, one for each level
};

// ---- CMake

bool identifier_start(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
bool identifier_char(char c) { return identifier_start(c) || (c >= '0' && c <= '9'); }

class CMake {
 public:
  CMake(std::string_view source, core::Structure& out) : _s(source), _out(out), _lines(line_count(source)) {}

  void read() {
    while (true) {
      if (!skip_space_and_comments()) break;
      if (_i >= _s.size()) break;
      if (!identifier_start(_s[_i])) {
        step();
        continue;
      }
      const std::size_t begin = _i;
      while (_i < _s.size() && identifier_char(_s[_i])) ++_i;
      const std::string command = core::folded(_s.substr(begin, _i - begin));
      const std::uint32_t first = _line;
      while (_i < _s.size() && (_s[_i] == ' ' || _s[_i] == '\t')) ++_i;
      if (_i >= _s.size() || _s[_i] != '(') continue;
      ++_i;
      std::vector<std::string> args;
      std::vector<std::uint32_t> lines;
      if (!arguments(args, lines)) break;  // unclosed: nothing after it can be trusted
      invoked(command, args, lines, {first, _line});
    }
    for (const std::int32_t index : _open)
      _out.symbols[static_cast<std::size_t>(index)].span.last_line = std::max(_lines, _out.symbols[static_cast<std::size_t>(index)].span.first_line);
  }

 private:
  void step() {
    if (_s[_i] == '\n') ++_line;
    ++_i;
  }

  // A bracket's opening at _i, [=*[, and the number of '=' it holds.
  std::optional<std::size_t> bracket_at(std::size_t at) const {
    if (at >= _s.size() || _s[at] != '[') return std::nullopt;
    std::size_t eq = 0;
    while (at + 1 + eq < _s.size() && _s[at + 1 + eq] == '=') ++eq;
    if (at + 1 + eq < _s.size() && _s[at + 1 + eq] == '[') return eq;
    return std::nullopt;
  }

  // Past the bracket opening at _i to its close; false when it never closes.
  bool skip_bracket(std::size_t eq) {
    const std::string close = "]" + std::string(eq, '=') + "]";
    const std::size_t end = _s.find(close, _i + eq + 2);
    if (end == std::string_view::npos) {
      _i = _s.size();
      return false;
    }
    while (_i < end + close.size()) step();
    return true;
  }

  // Past a comment at _i ('#'); false when a bracket comment never closes.
  bool skip_comment() {
    ++_i;
    if (const auto eq = bracket_at(_i)) return skip_bracket(*eq);
    while (_i < _s.size() && _s[_i] != '\n') ++_i;
    return true;
  }

  bool skip_space_and_comments() {
    while (_i < _s.size()) {
      const char c = _s[_i];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        step();
      } else if (c == '#') {
        if (!skip_comment()) return false;
      } else {
        break;
      }
    }
    return true;
  }

  // The arguments after '(' through the matching ')', each as written; false when unclosed.
  bool arguments(std::vector<std::string>& args, std::vector<std::uint32_t>& lines) {
    std::size_t depth = 1;
    std::string current;
    const auto end_argument = [&] {
      if (!current.empty() && args.size() < max_args) {
        args.push_back(std::move(current));
        lines.push_back(_line);
      }
      current.clear();
    };
    while (_i < _s.size()) {
      const char c = _s[_i];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        end_argument();
        step();
      } else if (c == '#') {
        end_argument();
        if (!skip_comment()) return false;
      } else if (c == '(') {
        end_argument();
        ++depth;
        ++_i;
      } else if (c == ')') {
        end_argument();
        ++_i;
        if (--depth == 0) return true;
      } else if (c == '"') {
        end_argument();
        const std::size_t begin = _i;
        ++_i;
        while (_i < _s.size() && _s[_i] != '"') {
          if (_s[_i] == '\\' && _i + 1 < _s.size()) step();
          step();
        }
        if (_i >= _s.size()) return false;
        ++_i;
        current = std::string(_s.substr(begin, _i - begin));
        end_argument();
      } else if (current.empty() && bracket_at(_i)) {
        const std::size_t begin = _i;
        if (!skip_bracket(*bracket_at(_i))) return false;
        current = std::string(_s.substr(begin, _i - begin));
        end_argument();
      } else {
        if (c == '\\' && _i + 1 < _s.size()) {
          if (current.size() < max_arg) current += c;
          step();
        }
        if (current.size() < max_arg) current += _s[_i];
        step();
      }
    }
    return false;
  }

  static bool known_name(const std::vector<std::string>& args) { return !args.empty() && args[0].find('$') == std::string::npos && args[0][0] != '"'; }

  static std::string call(std::string_view command, const std::vector<std::string>& args, std::size_t count) {
    std::string out = std::string(command) + "(";
    for (std::size_t k = 0; k < args.size() && k < count; ++k) out += (k > 0 ? " " : "") + args[k];
    return out + ")";
  }

  std::int32_t parent() const { return _open.empty() ? -1 : _open.back(); }

  // The names a target command gives as targets: each a use of the target it names, on its own
  // line. Keywords (PUBLIC, PROPERTIES) and values with a variable, a generator expression or a
  // flag in them are not names.
  void used(const std::string& command, const std::vector<std::string>& args, const std::vector<std::uint32_t>& lines) {
    const bool targets = command.starts_with("target_") || command == "add_dependencies" || command == "set_target_properties";
    if (!targets) return;
    for (std::size_t k = 0; k < args.size(); ++k) {
      const std::string& a = args[k];
      if (command == "set_target_properties" && a == "PROPERTIES") break;
      if (a.empty() || !identifier_start(a[0])) continue;
      if (std::any_of(a.begin(), a.end(), [](char c) { return !identifier_char(c) && c != ':' && c != '-' && c != '.'; })) continue;
      if (std::all_of(a.begin(), a.end(), [](char c) { return (c >= 'A' && c <= 'Z') || c == '_'; })) continue;
      core::Occurrence o;
      o.name = a;
      o.line = lines[k];
      o.enclosing = parent();
      _out.occurrences.push_back(std::move(o));
    }
  }

  void invoked(const std::string& command, const std::vector<std::string>& args, const std::vector<std::uint32_t>& lines, Span span) {
    if (_ignored == 0) used(command, args, lines);
    if (command == "function" || command == "macro") {
      if (_ignored > 0 || _open.size() >= max_nesting || !known_name(args)) {
        ++_ignored;
        return;
      }
      const SymbolKind kind = command == "function" ? SymbolKind::function : SymbolKind::macro;
      _open.push_back(add(_out, kind, args[0], call(command, args, args.size()), {span.first_line, span.first_line}, parent()));
    } else if (command == "endfunction" || command == "endmacro") {
      if (_ignored > 0) {
        --_ignored;
      } else if (!_open.empty()) {
        _out.symbols[static_cast<std::size_t>(_open.back())].span.last_line = span.last_line;
        _open.pop_back();
      }
    } else if (command == "add_library" || command == "add_executable" || command == "add_custom_target") {
      if (!known_name(args)) return;
      // The target's kind, STATIC or INTERFACE or ALIAS, when one follows the name.
      static constexpr std::string_view kinds[] = {"STATIC",   "SHARED",  "MODULE", "OBJECT",        "INTERFACE", "ALIAS",
                                                   "IMPORTED", "UNKNOWN", "WIN32",  "MACOSX_BUNDLE", "ALL"};
      const bool keyword = args.size() > 1 && std::find(std::begin(kinds), std::end(kinds), args[1]) != std::end(kinds);
      add(_out, SymbolKind::target, args[0], call(command, args, keyword ? 2 : 1), span, parent());
    } else if (command == "option") {
      if (!known_name(args)) return;
      add(_out, SymbolKind::variable, args[0], call(command, args, args.size()), span, parent());
    }
  }

  static constexpr std::size_t max_args = 64;  // arguments kept of one command; the rest are skipped
  static constexpr std::size_t max_arg = 512;  // bytes kept of one unquoted argument

  std::string_view _s;
  core::Structure& _out;
  std::uint32_t _lines;
  std::size_t _i = 0;
  std::uint32_t _line = 1;
  std::vector<std::int32_t> _open;  // the functions and macros not yet ended, innermost last
  std::size_t _ignored = 0;         // those opened past the nesting bound or without a name
};

}  // namespace

core::Structure markdown_outline(std::string_view source) {
  core::Structure out;
  Markdown(source, out).read();
  return out;
}

core::Structure cmake_outline(std::string_view source) {
  core::Structure out;
  CMake(source, out).read();
  return out;
}

unsigned long long probe_outlines(std::string_view bytes) {
  unsigned long long seen = 0;
  const std::uint32_t lines = line_count(bytes);
  for (const core::Structure& s : {markdown_outline(bytes), cmake_outline(bytes)}) {
    for (std::size_t k = 0; k < s.symbols.size(); ++k) {
      const Symbol& symbol = s.symbols[k];
      if (symbol.span.first_line < 1 || symbol.span.first_line > symbol.span.last_line || symbol.span.last_line > lines) std::abort();
      if (symbol.signature.size() > 4 * max_signature + 3) std::abort();  // a stray byte shows as \xNN
      if (symbol.parent >= 0) {
        if (static_cast<std::size_t>(symbol.parent) >= k) std::abort();
        const Span outer = s.symbols[static_cast<std::size_t>(symbol.parent)].span;
        if (symbol.span.first_line < outer.first_line || symbol.span.first_line > outer.last_line) std::abort();
      }
    }
    seen += s.symbols.size();
  }
  return seen;
}

}  // namespace argus::lang

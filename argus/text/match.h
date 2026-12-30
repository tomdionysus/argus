//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The matcher: a parsed pattern compiled to a program for a Pike VM, which runs every thread in
// step over the runes of a line, so a match takes time linear in the line whatever the pattern;
// nothing backtracks and no pattern runs away. A pattern that is a plain string, or a plain
// string with ASCII case folded, is found by substring search instead.
//
// Matching is per line: ^ and $ are the line's ends, and a line holds no line break.
//
// Thread safety: a Matcher keeps its scratch space between calls; one thread at a time.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "argus/text/regex.h"

namespace argus::text {

inline constexpr std::size_t max_program = 50000;

class Matcher {
 public:
  // Nothing, with the reason in error, when the program would pass max_program.
  static std::optional<Matcher> compile(const Regex& regex, std::string& error);

  // Whether the pattern matches somewhere in `line`.
  bool matches(std::string_view line);

  std::size_t program_size() const { return _program.size(); }
  bool is_literal() const { return _literal.has_value(); }
  // Strings of two bytes or more, one of which every match holds (some ASCII-folded), by which
  // lines are passed over before the machine runs; empty when the pattern has none.
  std::vector<std::string> required() const;

 private:
  enum class Op : std::uint8_t { runes, split, jump, match, line_start, line_end, word_boundary, not_word_boundary };
  struct Inst {
    Op op = Op::match;
    std::uint32_t x = 0;  // split, jump: the next instruction; runes: the first range
    std::uint32_t y = 0;  // split: the other; runes: one past the last range
  };

  bool emit(const Regex& regex);
  std::uint32_t add(Inst inst);
  bool run(std::string_view line);
  bool literal_match(std::string_view line) const;
  void follow(std::uint32_t pc, std::vector<std::uint32_t>& list, std::size_t at, char32_t before, char32_t after, std::string_view line);

  std::vector<Inst> _program;
  std::vector<RuneRange> _ranges;
  std::optional<std::string> _literal;  // folded when _literal_fold
  bool _literal_fold = false;
  struct Required {
    std::string text;
    bool fold = false;  // text is folded, and is found in the line with its letters folded
  };
  std::vector<Required> _required;
  bool _too_large = false;

  // Scratch: the thread lists and the step at which each instruction was last added.
  std::vector<std::uint32_t> _current;
  std::vector<std::uint32_t> _next;
  std::vector<std::uint32_t> _stack;
  std::vector<std::uint64_t> _seen;
  std::uint64_t _step = 0;
};

}  // namespace argus::text

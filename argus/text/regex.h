//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The regular expression parser: the common syntax (RE2's, less what needs backtracking) to a
// tree the trigram planner and the matcher both read. Patterns are UTF-8 and match codepoints; a
// byte that is not part of a valid UTF-8 sequence stands for itself, as the rune 0x110000 + byte,
// so a pattern can find any line a file holds. Case folding is ASCII, like the trigram index.
//
//   literals and escapes   a  \.  \t \n \r \f \v \a  \xHH  \x{H...}
//   classes                [abc] [^a-z] [[:alpha:]] \d \D \w \W \s \S  .
//   assertions             ^ $ (the line's ends)  \A \z  \b \B
//   groups                 (x) (?:x) (?P<n>x) (?<n>x)  flags (?i) (?-i) (?i:x)
//   repetition             * + ? {n} {n,} {n,m}, each optionally lazy with ?
//
// Refused, with a reason: back-references, look-around, possessive or doubled repetition. The
// parser is bounded: 4096 bytes of pattern, nesting 100 deep, counts up to 1000.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace argus::text {

// One past the last rune: Unicode's codepoints, then the 256 raw bytes.
inline constexpr char32_t rune_limit = 0x110100;
inline constexpr char32_t raw_byte_base = 0x110000;

struct RuneRange {
  char32_t lo = 0;
  char32_t hi = 0;  // inclusive
  bool operator==(const RuneRange&) const = default;
};

struct Regex {
  enum class Kind : std::uint8_t { empty, runes, concat, alternate, repeat, line_start, line_end, word_boundary, not_word_boundary };
  Kind kind = Kind::empty;
  std::vector<RuneRange> ranges;  // runes: sorted, disjoint, not adjacent; a literal is one rune
  std::vector<Regex> children;    // concat and alternate: two or more; repeat: one
  int min = 0;                    // repeat
  int max = -1;                   // repeat; -1 is unbounded
};

struct ParseOptions {
  bool ignore_case = false;
  bool literal = false;  // the pattern is a string to find, not an expression
};

inline constexpr std::size_t max_pattern_bytes = 4096;
inline constexpr int max_nesting = 100;
inline constexpr int max_count = 1000;

// The parsed pattern, or nothing with "<what> at byte <n>" in error.
std::optional<Regex> parse_regex(std::string_view pattern, const ParseOptions& options, std::string& error);

// A compact form for tests and diagnostics: a, cat(a b), alt(a b), rep{1,}(a), [a-z], [^a], ., ^.
std::string describe(const Regex& regex);

// The rune at `at` and its length in bytes; a byte that does not begin a valid sequence is a raw
// byte, of length 1.
char32_t decode_rune(std::string_view bytes, std::size_t at, std::size_t& length);

// The bytes of a rune: its UTF-8 encoding, or the one raw byte it stands for.
std::string encode_rune(char32_t rune);

}  // namespace argus::text

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// Properties the trigram planner and the matcher keep together, over many generated patterns: the
// matcher agrees with a plain reference, and a line it matches is never in a file the plan rules
// out.

#include <gtest/gtest.h>

#include <random>
#include <set>
#include <string>

#include "argus/text/match.h"
#include "argus/text/plan.h"
#include "argus/text/probe.h"
#include "argus/text/trigram.h"

namespace argus::text {
namespace {

// Where a match of `r` starting at `from` can end, rune by rune; exponential at worst, which is
// fine for these short lines.
std::set<std::size_t> ends(const Regex& r, std::string_view line, std::size_t from) {
  const auto rune_at = [&](std::size_t at, std::size_t& length) { return decode_rune(line, at, length); };
  const auto is_word = [&](std::size_t at, bool before) {
    if (before ? at == 0 : at >= line.size()) return false;
    std::size_t length = 0;
    char32_t c = 0;
    if (before) {
      std::size_t start = 0;
      while (start < at) {  // the rune that ends at `at`
        c = rune_at(start, length);
        start += length;
      }
    } else {
      c = rune_at(at, length);
    }
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
  };
  switch (r.kind) {
    case Regex::Kind::empty:
      return {from};
    case Regex::Kind::line_start:
      return from == 0 ? std::set<std::size_t>{from} : std::set<std::size_t>{};
    case Regex::Kind::line_end:
      return from == line.size() ? std::set<std::size_t>{from} : std::set<std::size_t>{};
    case Regex::Kind::word_boundary:
    case Regex::Kind::not_word_boundary: {
      const bool boundary = is_word(from, true) != is_word(from, false);
      return boundary == (r.kind == Regex::Kind::word_boundary) ? std::set<std::size_t>{from} : std::set<std::size_t>{};
    }
    case Regex::Kind::runes: {
      if (from >= line.size()) return {};
      std::size_t length = 0;
      const char32_t c = rune_at(from, length);
      for (const auto range : r.ranges) {
        if (range.lo <= c && c <= range.hi) return {from + length};
      }
      return {};
    }
    case Regex::Kind::concat: {
      std::set<std::size_t> at{from};
      for (const auto& child : r.children) {
        std::set<std::size_t> next;
        for (const auto p : at) next.merge(ends(child, line, p));
        at = std::move(next);
      }
      return at;
    }
    case Regex::Kind::alternate: {
      std::set<std::size_t> out;
      for (const auto& child : r.children) out.merge(ends(child, line, from));
      return out;
    }
    case Regex::Kind::repeat: {
      // Copies past min + the line's length add no end an earlier count did not have.
      const std::size_t limit = r.max >= 0 ? static_cast<std::size_t>(r.max) : r.min + line.size() + 1;
      std::set<std::size_t> out;
      std::set<std::size_t> at{from};
      for (std::size_t count = 0; !at.empty(); ++count) {
        if (count >= static_cast<std::size_t>(r.min)) out.insert(at.begin(), at.end());
        if (count == limit) break;
        std::set<std::size_t> next;
        for (const auto p : at) next.merge(ends(r.children[0], line, p));
        at = std::move(next);
      }
      return out;
    }
  }
  return {};
}

bool reference(const Regex& r, std::string_view line) {
  std::size_t from = 0;
  while (true) {  // from each rune's start, and the line's end
    if (!ends(r, line, from).empty()) return true;
    if (from == line.size()) return false;
    std::size_t length = 0;
    decode_rune(line, from, length);
    from += length;
  }
}

class Generator {
 public:
  explicit Generator(std::uint32_t seed) : _random(seed) {}

  std::string pattern(int depth = 0) {
    std::string out;
    const int parts = pick(1, 4);
    for (int i = 0; i < parts; ++i) out += piece(depth);
    return out;
  }

  std::string line() {
    static constexpr std::string_view alphabet[] = {"a", "b", "c", "A", "B", " ", "_", "\xc3\xa9", "\xff"};
    std::string out;
    const int length = pick(0, 12);
    for (int i = 0; i < length; ++i) out += alphabet[pick(0, std::size(alphabet) - 1)];
    return out;
  }

  int pick(int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(_random); }

 private:
  std::string piece(int depth) {
    static constexpr std::string_view atoms[] = {"a", "b", "c", "A", ".", "[ab]", "[^a]", "\\w", "\\x{e9}", "\xff", "^", "$", "\\b", "\\B", "\\n"};
    std::string out;
    if (depth < 3 && pick(0, 4) == 0) {
      out = "(" + pattern(depth + 1);
      while (pick(0, 2) == 0) out += "|" + pattern(depth + 1);
      out += ")";
      if (pick(0, 6) == 0) out = "(?i:" + out + ")";
    } else {
      out = atoms[pick(0, std::size(atoms) - 1)];
    }
    static constexpr std::string_view repeats[] = {"*", "+", "?", "{2}", "{1,2}", "{0,1}", "{2,}"};
    if (out != "^" && out != "$" && out != "\\b" && out != "\\B" && pick(0, 3) == 0) out += repeats[pick(0, std::size(repeats) - 1)];
    return out;
  }

  std::mt19937 _random;
};

TEST(SearchProperty, TheMatcherAgreesWithAPlainReference) {
  Generator generate(20261229);
  int matched = 0;
  for (int i = 0; i < 3000; ++i) {
    const std::string pattern = generate.pattern();
    const bool fold = generate.pick(0, 4) == 0;
    std::string error;
    auto regex = parse_regex(pattern, {.ignore_case = fold}, error);
    ASSERT_TRUE(regex) << pattern << ": " << error;
    auto matcher = Matcher::compile(*regex, error);
    ASSERT_TRUE(matcher) << pattern << ": " << error;
    for (int j = 0; j < 8; ++j) {
      const std::string line = generate.line();
      const bool expected = reference(*regex, line);
      ASSERT_EQ(matcher->matches(line), expected) << "pattern " << pattern << " line \"" << line << "\" tree " << describe(*regex);
      matched += expected ? 1 : 0;
    }
  }
  EXPECT_GT(matched, 2000);  // the generator reaches both answers
}

TEST(SearchProperty, NoPlanRulesOutALineThatMatches) {
  Generator generate(4242);
  int checked = 0;
  for (int i = 0; i < 3000; ++i) {
    const std::string pattern = generate.pattern();
    const bool fold = generate.pick(0, 4) == 0;
    std::string error;
    auto regex = parse_regex(pattern, {.ignore_case = fold}, error);
    ASSERT_TRUE(regex) << pattern << ": " << error;
    auto matcher = Matcher::compile(*regex, error);
    ASSERT_TRUE(matcher);
    const TrigramQuery query = plan(*regex);
    for (int j = 0; j < 8; ++j) {
      // A file of a few lines, one of which may match.
      std::string file = generate.line() + "\n" + generate.line() + "\n" + generate.line();
      bool any = false;
      std::size_t start = 0;
      while (start <= file.size()) {
        const auto end = std::min(file.find('\n', start), file.size());
        any = any || matcher->matches(std::string_view(file).substr(start, end - start));
        start = end + 1;
      }
      if (!any) continue;
      ++checked;
      ASSERT_TRUE(accepts(query, trigrams(file))) << "pattern " << pattern << " plan " << describe(query) << " file \"" << file << "\"";
    }
  }
  EXPECT_GT(checked, 2000);
}

TEST(SearchProperty, AcceptsReadsTheQuery) {
  std::string error;
  const auto q = plan(*parse_regex("(abc|abd)e", {}, error));
  EXPECT_TRUE(accepts(q, trigrams("xabce")));
  EXPECT_TRUE(accepts(q, trigrams("ABDE")));
  EXPECT_FALSE(accepts(q, trigrams("abc abd")));  // neither branch whole
  EXPECT_TRUE(accepts(q, trigrams("abc bce")));
  EXPECT_FALSE(accepts(plan(*parse_regex("a\\nb", {}, error)), trigrams("anything")));
  EXPECT_TRUE(accepts(plan(*parse_regex("a.b", {}, error)), {}));
}

// The fuzz target's body over deterministic mutations of a few seeds, so that a plain test build
// runs it too; it aborts if a plan rules out a text holding a match.
TEST(SearchProperty, SurvivesMutatedPatterns) {
  using namespace std::literals;
  const std::string seeds[] = {
      "\0(abc|abd)e\0xabde\nabce"s,    "\1h[e-l]+o\\b\0say HELLO\nhelp"s, "\0\\d{3}-\\d{4}\0call 555-1234"s,
      "\2a.b(\0x = a.b(1)"s,           "\0^caf.$\0caf\xc3\xa9"s,          "\0(a*)*b\0aaaa"s,
      "\0x(?i:ab)?c{2,3}\\B\0xABccc"s, "\0[^\\n]\\x{e9}|\xff\0\xff"s,
  };
  constexpr std::string_view alphabet =
      "ab()[]^$|*+?{},-.\\dwsbBx\n\0\xc3\xa9\xff"
      "1i:"sv;
  std::mt19937 random(7);
  const auto pick = [&](std::size_t n) { return std::uniform_int_distribution<std::size_t>(0, n - 1)(random); };
  for (int i = 0; i < 5000; ++i) {
    std::string input = seeds[pick(std::size(seeds))];
    const int edits = 1 + static_cast<int>(pick(4));
    for (int e = 0; e < edits; ++e) {
      const std::size_t at = pick(input.size() + 1);
      switch (pick(3)) {
        case 0:
          input.insert(at, 1, alphabet[pick(alphabet.size())]);
          break;
        case 1:
          if (at < input.size()) input.erase(at, 1);
          break;
        default:
          if (at < input.size()) input[at] = alphabet[pick(alphabet.size())];
          break;
      }
    }
    probe(input);
  }
}

}  // namespace
}  // namespace argus::text

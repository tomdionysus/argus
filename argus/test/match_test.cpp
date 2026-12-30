//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/match.h"

#include <gtest/gtest.h>

#include <string>

namespace argus::text {
namespace {

Matcher compiled(std::string_view pattern, ParseOptions options = {}) {
  std::string error;
  auto regex = parse_regex(pattern, options, error);
  EXPECT_TRUE(regex) << pattern << ": " << error;
  auto matcher = Matcher::compile(*regex, error);
  EXPECT_TRUE(matcher) << pattern << ": " << error;
  return std::move(*matcher);
}

bool matches(std::string_view pattern, std::string_view line, ParseOptions options = {}) { return compiled(pattern, options).matches(line); }

TEST(Match, FindsStringsAnywhereInALine) {
  EXPECT_TRUE(matches("hello", "say hello there"));
  EXPECT_TRUE(matches("hello", "hello"));
  EXPECT_FALSE(matches("hello", "help"));
  EXPECT_FALSE(matches("hello", "Hello"));
  EXPECT_TRUE(matches("hello", "HeLLo", {.ignore_case = true}));
  EXPECT_TRUE(matches("(?i)hello", "xHELLO"));
  EXPECT_TRUE(matches("a.b(", "x = a.b(1)", {.literal = true}));
  EXPECT_FALSE(matches("a.b(", "axb(", {.literal = true}));
  EXPECT_TRUE(matches("", ""));
  EXPECT_TRUE(matches("", "anything"));
}

TEST(Match, MatchesClassesAlternationAndRepetition) {
  EXPECT_TRUE(matches("[0-9]+-[0-9]+", "call 555-1234"));
  EXPECT_FALSE(matches("[0-9]+-[0-9]+", "call 555-"));
  EXPECT_TRUE(matches("\\d{3}-\\d{4}", "555-1234"));
  EXPECT_FALSE(matches("\\d{3}-\\d{4}", "55-1234"));
  EXPECT_TRUE(matches("cat|dog", "hotdog"));
  EXPECT_FALSE(matches("cat|dog", "cow"));
  EXPECT_TRUE(matches("^a{2,3}$", "aa"));
  EXPECT_TRUE(matches("^a{2,3}$", "aaa"));
  EXPECT_FALSE(matches("^a{2,3}$", "a"));
  EXPECT_FALSE(matches("^a{2,3}$", "aaaa"));
  EXPECT_TRUE(matches("^(ab)+$", "ababab"));
  EXPECT_FALSE(matches("^(ab)+$", "ababa"));
  EXPECT_TRUE(matches("^x*$", ""));
  EXPECT_TRUE(matches("^colou?r$", "color"));
  EXPECT_TRUE(matches("^colou??r$", "colour"));
  EXPECT_TRUE(matches("^[^a-z]+$", "ABC123"));
  EXPECT_FALSE(matches("^[^a-z]+$", "ABc"));
  EXPECT_TRUE(matches("^.*$", "anything at all"));
}

TEST(Match, AnchorsAtTheLinesEndsAndWordBoundaries) {
  EXPECT_TRUE(matches("^foo", "foo bar"));
  EXPECT_FALSE(matches("^foo", " foo"));
  EXPECT_TRUE(matches("bar$", "foo bar"));
  EXPECT_FALSE(matches("bar$", "bar "));
  EXPECT_TRUE(matches("\\bfoo\\b", "a foo b"));
  EXPECT_TRUE(matches("\\bfoo\\b", "foo"));
  EXPECT_FALSE(matches("\\bfoo\\b", "food"));
  EXPECT_FALSE(matches("\\bfoo\\b", "_foo"));
  EXPECT_TRUE(matches("\\Boo\\B", "fool"));
  EXPECT_FALSE(matches("\\Boo", "oo"));
  EXPECT_TRUE(matches("^$", ""));
  EXPECT_FALSE(matches("^$", " "));
}

TEST(Match, MatchesRunesAndRawBytes) {
  EXPECT_TRUE(matches("^caf.$", "caf\xc3\xa9"));
  EXPECT_TRUE(matches("^caf[\\x{e9}]$", "caf\xc3\xa9"));
  EXPECT_FALSE(matches("^caf..$", "caf\xc3\xa9"));
  // A byte that is not UTF-8 is its own rune, apart from the codepoint of the same number.
  EXPECT_TRUE(matches("\xff", "a\xff b"));
  EXPECT_FALSE(matches("\xff", "a\xc3\xbf b"));
  EXPECT_TRUE(matches("\\x{ff}", "a\xc3\xbf b"));
  EXPECT_FALSE(matches("\\x{ff}", "a\xff b"));
  EXPECT_TRUE(matches("^.$", "\xff"));
  // A raw byte in a literal is not found inside a valid sequence.
  EXPECT_FALSE(matches("\xc3", "\xc3\xa9", {.literal = true}));
  EXPECT_TRUE(matches("\xc3", "\xc3z", {.literal = true}));
}

TEST(Match, TakesTimeLinearInTheLine) {
  // Patterns that send a backtracking matcher exponential: these finish at once.
  const std::string as(20000, 'a');
  EXPECT_FALSE(matches("(a*)*b", as));
  EXPECT_FALSE(matches("(a|aa)+$b", as));
  EXPECT_FALSE(matches("^(x+x+)+y", std::string(20000, 'x')));
  EXPECT_TRUE(matches("(a*)*$", as));
}

TEST(Match, RefusesAProgramPastItsBound) {
  std::string error;
  auto regex = parse_regex("((a{1000}){1000}){1000}", {}, error);
  ASSERT_TRUE(regex) << error;
  EXPECT_FALSE(Matcher::compile(*regex, error));
  EXPECT_EQ(error, "pattern needs more than 50000 instructions to match");
  auto small = parse_regex("a{1000}", {}, error);
  ASSERT_TRUE(small);
  EXPECT_TRUE(Matcher::compile(*small, error));
}

TEST(Match, FindsPlainStringsWithoutTheMachine) {
  EXPECT_TRUE(compiled("hello").is_literal());
  EXPECT_TRUE(compiled("hello", {.ignore_case = true}).is_literal());
  EXPECT_TRUE(compiled("caf\xc3\xa9").is_literal());
  EXPECT_TRUE(compiled("a.b(", {.literal = true}).is_literal());
  EXPECT_FALSE(compiled("h.llo").is_literal());
  EXPECT_FALSE(compiled("(?i:a)B").is_literal());
  EXPECT_FALSE(compiled("\xc3").is_literal());
  EXPECT_FALSE(compiled("^hello").is_literal());
  EXPECT_TRUE(matches("(?i:a)B", "AB"));
  EXPECT_FALSE(matches("(?i:a)B", "Ab"));
}

// A line holding none of the strings one of which every match holds is passed over without
// running the machine.
TEST(Match, PassesOverLinesWithoutTheStringEveryMatchHolds) {
  using Strings = std::vector<std::string>;
  EXPECT_EQ(compiled("class \\w+ final").required(), Strings{"class "});
  EXPECT_EQ(compiled("std::unique_ptr<\\w+>").required(), Strings{"std::unique_ptr<"});
  EXPECT_EQ(compiled("(?i)dead[a-z]+line").required(), Strings{"dead"});  // folded
  EXPECT_EQ(compiled("^x\\d+_name$").required(), Strings{"_name"});
  EXPECT_EQ(compiled("TODO|FIXME").required(), (Strings{"TODO", "FIXME"}));  // one of them
  EXPECT_EQ(compiled("TODO\\(\\w+\\)|FIXME|x+").required(), Strings{});
  EXPECT_EQ(compiled("a|b").required(), Strings{});
  EXPECT_EQ(compiled("[ab]c").required(), Strings{});  // one byte filters nothing worth the search
  EXPECT_EQ(compiled("ca(f\xc3\xa9)?t").required(), Strings{"ca"});
  EXPECT_EQ(compiled("x\xc3y").required(), Strings{});  // raw bytes are not searched for
  EXPECT_TRUE(matches("(?i)dead[a-z]+line", "a DeadXLine here"));
  EXPECT_FALSE(matches("(?i)dead[a-z]+line", "a dea dline here"));
  EXPECT_TRUE(matches("class \\w+ final", "class Store final {"));
  EXPECT_FALSE(matches("class \\w+ final", "struct Store final {"));
  EXPECT_TRUE(matches("TODO|FIXME", "// FIXME: later"));
  EXPECT_FALSE(matches("TODO|FIXME", "// fixme: later"));
}

}  // namespace
}  // namespace argus::text

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/regex.h"

#include <gtest/gtest.h>

namespace argus::text {
namespace {

std::string shape(std::string_view pattern, ParseOptions options = {}) {
  std::string error;
  const auto parsed = parse_regex(pattern, options, error);
  return parsed ? describe(*parsed) : "error: " + error;
}

TEST(Regex, ParsesLiteralsAndConcatenation) {
  EXPECT_EQ(shape("a"), "a");
  EXPECT_EQ(shape("abc"), "cat(a b c)");
  EXPECT_EQ(shape(""), "empty");
  EXPECT_EQ(shape("caf\xc3\xa9"), "cat(c a f [\\x{e9}])");
}

TEST(Regex, ParsesAlternationAndGroups) {
  EXPECT_EQ(shape("ab|c"), "alt(cat(a b) c)");
  EXPECT_EQ(shape("a(b|c)d"), "cat(a alt(b c) d)");
  EXPECT_EQ(shape("(?:x)"), "x");
  EXPECT_EQ(shape("(?P<name>x)(?<n>y)"), "cat(x y)");
  EXPECT_EQ(shape("a|"), "alt(a empty)");
  EXPECT_EQ(shape("()"), "empty");
}

TEST(Regex, ParsesRepetition) {
  EXPECT_EQ(shape("a*"), "rep{0,}(a)");
  EXPECT_EQ(shape("a+?"), "rep{1,}(a)");
  EXPECT_EQ(shape("a?"), "rep{0,1}(a)");
  EXPECT_EQ(shape("a{3}"), "rep{3,3}(a)");
  EXPECT_EQ(shape("a{2,}"), "rep{2,}(a)");
  EXPECT_EQ(shape("a{2,5}"), "rep{2,5}(a)");
  EXPECT_EQ(shape("ab*"), "cat(a rep{0,}(b))");
  EXPECT_EQ(shape("(ab)*"), "rep{0,}(cat(a b))");
  // A brace that does not open a repetition is itself.
  EXPECT_EQ(shape("a{"), "cat(a {)");
  EXPECT_EQ(shape("a{x}"), "cat(a { x })");
  EXPECT_EQ(shape("{"), "{");
}

TEST(Regex, ParsesClassesAndEscapes) {
  EXPECT_EQ(shape("[abc]"), "[a-c]");
  EXPECT_EQ(shape("[a-cx]"), "[a-cx]");
  EXPECT_EQ(shape("[]a]"), "[\\]a]");
  EXPECT_EQ(shape("[a-]"), "[\\-a]");
  EXPECT_EQ(shape("[^a]"), "[^a]");
  EXPECT_EQ(shape("\\d"), "[0-9]");
  EXPECT_EQ(shape("\\w"), "[0-9A-Z_a-z]");
  EXPECT_EQ(shape("[\\d_]"), "[0-9_]");
  EXPECT_EQ(shape("[[:upper:]]"), "[A-Z]");
  EXPECT_EQ(shape("\\."), "\\.");
  EXPECT_EQ(shape("\\t\\x41\\x{263a}"), "cat([\\x{9}] A [\\x{263a}])");
  EXPECT_EQ(shape("."), ".");
  EXPECT_EQ(shape("[^\\n]"), ".");
}

TEST(Regex, ParsesAssertions) {
  EXPECT_EQ(shape("^a$"), "cat(^ a $)");
  EXPECT_EQ(shape("\\bx\\B"), "cat(\\b x \\B)");
}

TEST(Regex, FoldsAsciiCaseWhenAsked) {
  ParseOptions fold;
  fold.ignore_case = true;
  EXPECT_EQ(shape("aB", fold), "cat([Aa] [Bb])");
  EXPECT_EQ(shape("[a-c]", fold), "[A-Ca-c]");
  EXPECT_EQ(shape("(?i)a"), "[Aa]");
  EXPECT_EQ(shape("x(?i:a)b"), "cat(x [Aa] b)");
  EXPECT_EQ(shape("1", fold), "1");
}

TEST(Regex, TakesALiteralAsItIs) {
  ParseOptions literal;
  literal.literal = true;
  EXPECT_EQ(shape("a.b(", literal), "cat(a \\. b \\()");
  EXPECT_EQ(shape("", literal), "empty");
  // A byte that is not UTF-8 stands for itself.
  EXPECT_EQ(shape("\xff", literal), "[\\x{1100ff}]");
  EXPECT_EQ(shape("\xff"), "[\\x{1100ff}]");
}

TEST(Regex, SaysWhyItCannotParse) {
  EXPECT_EQ(shape("(a"), "error: missing ) at byte 2");
  EXPECT_EQ(shape("a)"), "error: unexpected ) at byte 1");
  EXPECT_EQ(shape("*a"), "error: nothing to repeat at byte 0");
  EXPECT_EQ(shape("a|*"), "error: nothing to repeat at byte 2");
  EXPECT_EQ(shape("[a"), "error: missing ] at byte 0");
  EXPECT_EQ(shape("[z-a]"), "error: bad range z-a at byte 1");
  EXPECT_EQ(shape("\\q"), "error: unknown escape \\q at byte 0");
  EXPECT_EQ(shape("a\\"), "error: trailing \\ at byte 1");
  EXPECT_EQ(shape("(a)\\1"), "error: back-references are not supported at byte 3");
  EXPECT_EQ(shape("(?=a)"), "error: look-around is not supported at byte 0");
  EXPECT_EQ(shape("(?<!a)"), "error: look-around is not supported at byte 0");
  EXPECT_EQ(shape("a{1001}"), "error: repetition count above 1000 at byte 1");
  EXPECT_EQ(shape("a{3,2}"), "error: bad repetition {3,2} at byte 1");
  EXPECT_EQ(shape("a**"), "error: repetition of a repetition at byte 2");
  EXPECT_EQ(shape("a{2}{3}"), "error: repetition of a repetition at byte 4");
  EXPECT_EQ(shape("{3}"), "error: nothing to repeat at byte 0");
  EXPECT_EQ(shape("[[:nope:]]"), "error: unknown class [:nope:] at byte 1");
  EXPECT_EQ(shape("(?x)a"), "error: unknown flag x at byte 2");
  EXPECT_EQ(shape(std::string(200, '(') + std::string(200, ')')), "error: nesting deeper than 100 at byte 100");
  EXPECT_EQ(shape(std::string(5000, 'a')), "error: pattern longer than 4096 bytes");
}

}  // namespace
}  // namespace argus::text

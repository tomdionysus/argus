//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/plan.h"

#include <gtest/gtest.h>

namespace argus::text {
namespace {

std::string query(std::string_view pattern, bool literal = false) {
  ParseOptions options;
  options.literal = literal;
  std::string error;
  const auto parsed = parse_regex(pattern, options, error);
  if (!parsed) return "error: " + error;
  return describe(plan(*parsed));
}

TEST(Plan, ALiteralNeedsEachOfItsTrigrams) {
  EXPECT_EQ(query("hello"), "and(ell hel llo)");
  EXPECT_EQ(query("HeLLo"), "and(ell hel llo)");  // the index is folded; the matcher decides case
  EXPECT_EQ(query("(?i)hello"), "and(ell hel llo)");
  EXPECT_EQ(query("foo"), "foo");
  EXPECT_EQ(query("a.b(", true), "and(.b( a.b)");
}

TEST(Plan, WhatIsTooShortOrTooOpenMatchesEveryFile) {
  EXPECT_EQ(query(""), "all");
  EXPECT_EQ(query("ab"), "all");
  EXPECT_EQ(query("x*"), "all");
  EXPECT_EQ(query("a.b"), "all");
  EXPECT_EQ(query("\\d{3}-\\d{4}"), "all");
  EXPECT_EQ(query("^$"), "all");
}

TEST(Plan, AlternationNeedsOneBranch) {
  EXPECT_EQ(query("abc|def"), "or(abc def)");
  EXPECT_EQ(query("abc|de"), "all");
  EXPECT_EQ(query("[ab]cd"), "or(acd bcd)");
  EXPECT_EQ(query("(abc|abd)e"), "or(and(abc bce) and(abd bde))");
}

TEST(Plan, RepetitionKeepsWhatEveryMatchHolds) {
  EXPECT_EQ(query("abc+"), "abc");
  EXPECT_EQ(query("abc.*def"), "and(abc def)");
  EXPECT_EQ(query("(abcd)+"), "and(abc bcd)");
  EXPECT_EQ(query("ab{3}"), "and(abb bbb)");
  EXPECT_EQ(query("(abc)?def"), "def");
  EXPECT_EQ(query("x(abc)*y"), "all");
}

TEST(Plan, AssertionsAddNothing) {
  EXPECT_EQ(query("^foo\\b"), "foo");
  EXPECT_EQ(query("\\bfoo$"), "foo");
}

TEST(Plan, WhatCannotBeOnALineMatchesNoFile) {
  EXPECT_EQ(query("a\\nb"), "none");
  EXPECT_EQ(query("abc|x\\ny"), "abc");
  EXPECT_EQ(query("abc\\n?"), "abc");
}

TEST(Plan, SpellsBytesItCannotPrint) { EXPECT_EQ(query("caf\xc3\xa9"), "and(af\\xc3 caf f\\xc3\\xa9)"); }

}  // namespace
}  // namespace argus::text

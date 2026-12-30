//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/trigram.h"

#include <gtest/gtest.h>

#include <set>
#include <string>

namespace argus::text {
namespace {

std::uint32_t tri(const char* s) { return trigram(s[0], s[1], s[2]); }

TEST(Trigram, PacksThreeFoldedBytes) {
  EXPECT_EQ(tri("abc"), 0x616263u);
  EXPECT_EQ(tri("ABC"), tri("abc"));
  EXPECT_NE(tri("a_c"), tri("abc"));
  EXPECT_LT(trigram('\xff', '\xff', '\xff'), trigram_limit);
}

TEST(Trigram, ListsDistinctTrigramsAscending) {
  EXPECT_TRUE(trigrams("").empty());
  EXPECT_TRUE(trigrams("ab").empty());
  EXPECT_EQ(trigrams("abcd"), (std::vector<std::uint32_t>{tri("abc"), tri("bcd")}));
  EXPECT_EQ(trigrams("aaaaaa"), (std::vector<std::uint32_t>{tri("aaa")}));
  EXPECT_EQ(trigrams("Hello"), trigrams("hELLO"));
  EXPECT_EQ(trigrams("cba"), (std::vector<std::uint32_t>{tri("cba")}));
}

TEST(Trigram, LeavesOutTrigramsAcrossLines) {
  EXPECT_TRUE(trigrams("ab\ncd").empty());
  EXPECT_EQ(trigrams("ab\ncde"), (std::vector<std::uint32_t>{tri("cde")}));
  EXPECT_TRUE(trigrams("x\r\ny").empty());
}

// Past a megabyte the extraction switches to a bitmap; the answer must be the same.
TEST(Trigram, LargeTextGivesTheSameAnswer) {
  std::string text;
  std::uint64_t state = 0x2545f4914f6cdd1dULL;
  while (text.size() < (std::size_t{1} << 20) + 4096) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    const char c = static_cast<char>(state % 7 == 0 ? '\n' : 'a' + static_cast<int>(state % 26));
    text.push_back(c);
  }
  std::set<std::uint32_t> expected;
  for (std::size_t i = 0; i + 2 < text.size(); ++i) {
    if (text[i] == '\n' || text[i + 1] == '\n' || text[i + 2] == '\n') continue;
    expected.insert(tri(text.data() + i));
  }
  const auto got = trigrams(text);
  EXPECT_EQ(got, std::vector<std::uint32_t>(expected.begin(), expected.end()));
}

}  // namespace
}  // namespace argus::text

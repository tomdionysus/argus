//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include "argus/core/answer.h"
#include "argus/core/model.h"
#include "argus/core/text.h"
#include "argus/version.h"

namespace argus::core {
namespace {

TEST(Version, IsTheProjectVersion) {
  EXPECT_STREQ(version, "0.1.11");
  EXPECT_EQ(version_major, 0);
  EXPECT_EQ(version_minor, 1);
}

TEST(ContentHash, DiffersOnAnyChangeAndIsStable) {
  EXPECT_EQ(content_hash("hello"), content_hash("hello"));
  EXPECT_NE(content_hash("hello"), content_hash("hellp"));
  EXPECT_NE(content_hash(""), content_hash(std::string(1, '\0')));
  const std::string long_text(1000, 'x');
  std::string changed = long_text;
  changed[999] = 'y';
  EXPECT_NE(content_hash(long_text), content_hash(changed));
  EXPECT_NE(content_hash(std::string(16, 'a')), content_hash(std::string(17, 'a')));
}

// A NUL in the first block makes a file binary, as git and rg decide it; text that is not UTF-8
// (Latin-1, say) is still text (Tom, 2026-12-30).
TEST(Binary, NulInTheFirstBlock) {
  EXPECT_FALSE(looks_binary("int main() {}\n"));
  EXPECT_FALSE(looks_binary("caf\xc3\xa9\n"));
  EXPECT_TRUE(looks_binary(std::string("ab\0cd", 5)));
  EXPECT_TRUE(
      looks_binary(std::string("\xff\xfe"
                               "a\0",
                               4)));           // UTF-16
  EXPECT_FALSE(looks_binary("caf\xe9\n"));     // Latin-1
  EXPECT_FALSE(looks_binary("\xc0\x80"));      // overlong
  EXPECT_FALSE(looks_binary("\xed\xa0\x80"));  // surrogate
  EXPECT_TRUE(valid_utf8("caf\xc3\xa9", false));
  EXPECT_FALSE(valid_utf8("caf\xe9", false));
  EXPECT_FALSE(valid_utf8("\xc0\x80", false));
  EXPECT_FALSE(valid_utf8("\xed\xa0\x80", false));
  EXPECT_TRUE(valid_utf8("caf\xc3", true));
  // A sequence cut by the end of the first block is not held against the file.
  std::string text(8191, 'a');
  text += "\xc3\xa9";
  EXPECT_FALSE(looks_binary(text));
  // A NUL after the first block is not looked at.
  std::string late(9000, 'a');
  late[8500] = '\0';
  EXPECT_FALSE(looks_binary(late));
}

TEST(Text, Lines) {
  const std::string text = "one\r\ntwo\n\nfour";
  const auto starts = line_starts(text);
  ASSERT_EQ(starts.size(), 4u);
  EXPECT_EQ(line_at(text, starts, 1), "one");
  EXPECT_EQ(line_at(text, starts, 2), "two");
  EXPECT_EQ(line_at(text, starts, 3), "");
  EXPECT_EQ(line_at(text, starts, 4), "four");
  EXPECT_EQ(line_at(text, starts, 5), "");
  EXPECT_EQ(line_starts("a\n").size(), 1u);
}

TEST(Text, FoldTrimClipWords) {
  EXPECT_EQ(folded("MixedCase_9"), "mixedcase_9");
  EXPECT_EQ(trim("  \tx y \n"), "x y");
  EXPECT_EQ(clip("abcdef", 10), "abcdef");
  EXPECT_EQ(clip("abcdef", 3), "abc...");
  EXPECT_EQ(clip("a\xc3\xa9", 2), "a...");
  // What is shown is UTF-8 whatever the file holds: a stray byte is shown as \xNN.
  EXPECT_EQ(clip("caf\xe9"
                 " au lait",
                 100),
            "caf\\xe9 au lait");
  EXPECT_EQ(clip("\xc0\x80\xc3\xa9\xff", 100), "\\xc0\\x80\xc3\xa9\\xff");
  EXPECT_EQ(clip("\xe9\xe9\xe9\xe9", 2), "\\xe9\\xe9...");
  std::vector<std::string_view> out;
  words("int x = parse_line(buf2, 9a);", out);
  // One-byte words and runs that start with a digit are left out.
  ASSERT_EQ(out.size(), 3u);
  EXPECT_EQ(out[0], "int");
  EXPECT_EQ(out[1], "parse_line");
  EXPECT_EQ(out[2], "buf2");
}

TEST(Answer, StopsAtTheBudgetAndSaysWhatItLeftOut) {
  Answer answer(50);  // 200 bytes
  int shown = 0;
  for (int i = 0; i < 40; ++i) {
    if (answer.line("result line number " + std::to_string(i))) ++shown;
  }
  EXPECT_TRUE(answer.full());
  EXPECT_EQ(answer.omitted(), static_cast<std::size_t>(40 - shown));
  const auto text = answer.finish("path=");
  EXPECT_LE(text.size(), 200u + 80u);
  EXPECT_NE(text.find("more not shown; narrow with path="), std::string::npos);
  Answer small(800);
  small.line("x");
  EXPECT_EQ(small.finish("path="), "x\n");
}

// What is left out is counted by where it stands, so the note says whether the cut fell on the
// project's own code.
TEST(Answer, SaysWhereWhatItLeftOutStands) {
  const std::string row(60, 'x');
  Answer mixed(50);  // 200 bytes: three rows fit
  for (int i = 0; i < 3; ++i) EXPECT_TRUE(mixed.line(row));
  EXPECT_FALSE(mixed.line(row, 1));
  EXPECT_FALSE(mixed.line(row, 2, Origin::test));
  EXPECT_FALSE(mixed.line(row, 5, Origin::vendored));
  EXPECT_EQ(mixed.omitted(), 8u);
  EXPECT_TRUE(mixed.finish("a path").ends_with("... 8 more not shown (2 in tests, 5 in vendored code); narrow with a path or raise budget\n"))
      << mixed.finish("a path");

  Answer tests(50);
  for (int i = 0; i < 3; ++i) EXPECT_TRUE(tests.line(row));
  EXPECT_FALSE(tests.line(row, 4, Origin::test));
  EXPECT_TRUE(tests.finish("a path").ends_with("... 4 more not shown, all in tests; narrow with a path or raise budget\n")) << tests.finish("a path");

  Answer vendored(50);
  for (int i = 0; i < 3; ++i) EXPECT_TRUE(vendored.line(row));
  vendored.omit(7, Origin::vendored);
  EXPECT_TRUE(vendored.finish("").ends_with("... 7 more not shown, all in vendored code or raise budget\n")) << vendored.finish("");

  Answer own(50);
  for (int i = 0; i < 3; ++i) EXPECT_TRUE(own.line(row));
  EXPECT_FALSE(own.line(row, 3));
  EXPECT_TRUE(own.finish("a path").ends_with("... 3 more not shown; narrow with a path or raise budget\n")) << own.finish("a path");
}

TEST(Model, NamesRoundTrip) {
  for (int i = 0; i <= static_cast<int>(Language::yaml); ++i) {
    const auto language = static_cast<Language>(i);
    EXPECT_EQ(language_from_name(language_name(language)), language);
  }
  EXPECT_EQ(language_from_name("zsh"), Language::shell);
  EXPECT_EQ(language_from_name("cobol"), Language::none);
  for (int i = 0; i <= static_cast<int>(SymbolKind::alias); ++i) {
    SymbolKind kind{};
    ASSERT_TRUE(symbol_kind_from_name(symbol_kind_name(static_cast<SymbolKind>(i)), kind));
    EXPECT_EQ(kind, static_cast<SymbolKind>(i));
  }
  EXPECT_TRUE(is_scope(SymbolKind::namespace_));
  EXPECT_FALSE(is_scope(SymbolKind::function));
}

}  // namespace
}  // namespace argus::core

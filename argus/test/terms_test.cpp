//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/terms.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace argus::text {
namespace {

using List = std::vector<std::string>;

// The design's "Terms": split at `_`, digits, and the two changes of case; ASCII lowered.
TEST(Terms, SplitsIdentifiersIntoWords) {
  EXPECT_EQ(terms("enclosing_label"), (List{"enclos", "label"}));
  EXPECT_EQ(terms("fooBar"), (List{"foo", "bar"}));
  EXPECT_EQ(terms("HTTPServer"), (List{"http", "server"}));
  EXPECT_EQ(terms("parseURL"), (List{"pars", "url"}));
  EXPECT_EQ(terms("utf8Decode2x"), (List{"utf", "decod"}));
  EXPECT_EQ(terms("SCREAMING_SNAKE"), (List{"scream", "snak"}));
  EXPECT_EQ(terms("a.b->cd(ef, g)"), (List{"cd", "ef"}));
  EXPECT_EQ(terms("Retry  backoff,\nJITTER!"), (List{"retry", "backoff", "jitter"}));
  EXPECT_TRUE(terms("").empty());
  EXPECT_TRUE(terms("1234 __ -- x").empty());
}

// A byte of a multi-byte character is a letter; such a word is neither lowered nor stemmed.
TEST(Terms, KeepsWordsOutsideAsciiWhole) {
  EXPECT_EQ(terms("na\xc3\xafves caf\xc3\xa9"), (List{"na\xc3\xafves", "caf\xc3\xa9"}));
  EXPECT_EQ(terms("\xe6\x97\xa5\xe6\x9c\xac word"), (List{"\xe6\x97\xa5\xe6\x9c\xac", "word"}));
}

TEST(Terms, DropsPiecesTooShortOrTooLong) {
  EXPECT_EQ(terms("x yz"), (List{"yz"}));
  EXPECT_EQ(terms(std::string(32, 'q') + " " + std::string(33, 'q')), (List{std::string(32, 'q')}));
}

TEST(Terms, DropsStopWords) {
  EXPECT_EQ(terms("return the const value of this"), (List{"valu"}));
  EXPECT_EQ(terms("Where is the index refreshed?"), (List{"index", "refresh"}));
  EXPECT_EQ(terms("static void std::nullptr"), List{});
  for (const char* word : {"the", "of", "and", "is", "where", "return", "const", "void", "std", "nullptr", "self"}) EXPECT_TRUE(stop_word(word)) << word;
  // Words a search may well be about are kept, however common in code.
  for (const char* word : {"include", "import", "match", "delete", "type", "class", "string", "file", "index"}) EXPECT_FALSE(stop_word(word)) << word;
}

TEST(Terms, StemsEndingsToOneTerm) {
  const auto all = [](const List& words, const char* want) {
    for (const std::string& word : words) EXPECT_EQ(stem(word), want) << word;
  };
  all({"cache", "caches", "cached", "caching"}, "cach");
  all({"retry", "retries", "retried"}, "retry");
  all({"stop", "stops", "stopped", "stopping"}, "stop");
  all({"index", "indexes", "indexed", "indexing"}, "index");
  all({"file", "files", "filed", "filing"}, "fil");
  all({"share", "shares", "shared", "sharing"}, "shar");
  all({"call", "calls", "called", "calling"}, "call");
  all({"miss", "misses", "missed", "missing"}, "miss");
  all({"run", "runs", "running"}, "run");
  all({"id", "ids"}, "id");
  all({"caller", "callers"}, "caller");
}

TEST(Terms, LeavesWhatIsNotAnEnding) {
  for (const char* word : {"status", "address", "analysis", "bus", "ring", "string", "being", "need", "speed", "red", "use", "os", "fill"}) {
    EXPECT_EQ(stem(word), word) << word;
  }
  EXPECT_EQ(stem("exceeded"), "exceed");
  EXPECT_EQ(stem("classes"), "class");
  EXPECT_EQ(stem("dies"), "die");
  EXPECT_EQ(stem("caf\xc3\xa9s"), "caf\xc3\xa9s");
}

// A query and the text it is about meet on the same terms.
TEST(Terms, AQueryMeetsTheTextItIsAbout) {
  EXPECT_EQ(terms("retrying with backoff"), terms("Retries, backoffs"));
  EXPECT_EQ(terms("refresh the index"), (List{"refresh", "index"}));
  EXPECT_EQ(terms("Indexer::refresh() refreshes indexes"), (List{"indexer", "refresh", "refresh", "index"}));
  std::vector<std::string> seen;
  for_each_term("next_delay nextDelay", [&](std::string_view term) { seen.emplace_back(term); });
  EXPECT_EQ(seen, (List{"next", "delay", "next", "delay"}));
}

}  // namespace
}  // namespace argus::text

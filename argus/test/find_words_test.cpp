//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "argus/index/indexer.h"
#include "argus/lang/parser.h"
#include "argus/query/find.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::query {
namespace {

const std::string kRoot = "/w/r";

struct World {
  test::FakeFiles files;
  test::FakeProcess process;
  test::CaptureLog log;
  index::FileSet file_set{files, process};
  store::Store store{files, "/cache/argus/r", kRoot};
  lang::Parser parser;
  test::InlineExecutor executor;
  index::Indexer indexer{
      files, file_set, store, executor, [this](std::size_t, core::Language l, std::string_view s) { return parser.parse(l, s); }, port::Logger(log, "index")};

  World() {
    files.put(kRoot + "/net/dialer.h",
              "namespace net {\n"
              "// Waits longer after each failed attempt: retry with backoff.\n"
              "class Dialer {\n"
              " public:\n"
              "  int next_delay(int attempt);\n"
              "};\n"
              "}  // namespace net\n");
    files.put(kRoot + "/net/dialer.cpp",
              "#include \"net/dialer.h\"\n"
              "namespace net {\n"
              "// Doubles the backoff for each retry.\n"
              "int Dialer::next_delay(int attempt) { return attempt * 2; }\n"
              "}  // namespace net\n");
    files.put(kRoot + "/net/socket.cpp", "// Retry retry retry retry the send.\nint send_all(int fd) { return fd; }\n");
    files.put(kRoot + "/test/dialer_test.cpp", "// Retry backoff doubles.\nvoid dialer_waits() {}\n");
    files.put(kRoot + "/third_party/lib/pause.c", "/* retry backoff */\nint pause_then_retry(void) { return 0; }\n");
    files.put(kRoot + "/docs/network.md", "# Retrying\n\nThe dialer waits.\n");
    std::string long_body = "int summarise(int x) {\n";
    for (int i = 0; i < 40; ++i) long_body += "  x = x + alpha" + std::to_string(i) + " + beta + gamma + delta + epsilon;\n";
    long_body += "  return x;  // no backoff here\n}\n";
    files.put(kRoot + "/util/summary.cpp", long_body);
  }

  FindOutcome run(FindRequest request) {
    const auto report = indexer.refresh(kRoot, {});
    EXPECT_TRUE(report.ok) << report.error;
    return find(*store.snapshot(), request);
  }
};

std::vector<std::string> lines_of(const std::string& text) {
  std::vector<std::string> out;
  for (std::size_t at = 0; at < text.size();) {
    const std::size_t end = text.find('\n', at);
    out.push_back(text.substr(at, end - at));
    at = end == std::string::npos ? text.size() : end + 1;
  }
  return out;
}

// The line holding `needle`, counted from 0, or -1.
int line_with(const std::string& text, std::string_view needle) {
  const auto lines = lines_of(text);
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (lines[i].find(needle) != std::string::npos) return static_cast<int>(i);
  }
  return -1;
}

// The design's ranking: a definition holding every word stands above one holding one word many
// times, and a hit is a place, a signature and a qualified name.
TEST(FindWords, RanksTheDefinitionsHoldingEveryWordFirst) {
  World w;
  const auto out = w.run({.about = "retry backoff"});
  ASSERT_TRUE(out.ok) << out.error;
  const int dialer = line_with(out.text, "net/dialer.h:");
  const int delay = line_with(out.text, "net/dialer.cpp:4  int Dialer::next_delay(int attempt)  (net::Dialer::next_delay)");
  ASSERT_GT(dialer, 0) << out.text;
  ASSERT_GT(delay, 0) << out.text;
  EXPECT_LE(std::min(dialer, delay), 2) << out.text;
  const int socket = line_with(out.text, "send_all");
  if (socket >= 0) {
    EXPECT_GT(socket, dialer) << out.text;
    EXPECT_GT(socket, delay) << out.text;
  }
  EXPECT_EQ(out.text.rfind("matches for \"retry backoff\"", std::string::npos), out.text.find("matches for")) << out.text;
}

// Own code first, then tests, then vendored code, whatever their scores.
TEST(FindWords, ListsOwnCodeBeforeTestsAndVendoredCode) {
  World w;
  const auto out = w.run({.about = "retry backoff"});
  ASSERT_TRUE(out.ok) << out.error;
  const int own = line_with(out.text, "net/dialer");
  const int test = line_with(out.text, "test/dialer_test.cpp:");
  const int vendored = line_with(out.text, "third_party/lib/pause.c:");
  ASSERT_GT(own, 0) << out.text;
  ASSERT_GT(test, own) << out.text;
  ASSERT_GT(vendored, test) << out.text;
}

// The heading counts the matches, the weaker left out, and names a word nothing holds.
TEST(FindWords, SaysWhatItLeftOutAndWhatNothingHas) {
  World w;
  auto out = w.run({.about = "backoff jitter"});
  ASSERT_TRUE(out.ok) << out.error;
  const auto lines = lines_of(out.text);
  ASSERT_FALSE(lines.empty());
  EXPECT_EQ(lines[0], "4 matches for \"backoff jitter\"; 1 weaker left out; nothing has \"jitter\"") << out.text;
  EXPECT_EQ(line_with(out.text, "summarise"), -1) << out.text;
  EXPECT_EQ(out.definitions, 4u);
  out = w.run({.about = "jitter wobble"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "no match for \"jitter wobble\"; nothing has \"jitter\" or \"wobble\"\n");
  EXPECT_EQ(out.definitions, 0u);
}

// A file's own text is its path alone.
TEST(FindWords, AFilesOwnTextIsItsPath) {
  World w;
  const auto out = w.run({.about = "network"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(out.text, "1 match for \"network\"\ndocs/network.md\n");
}

// kind, lang and path choose among the documents; a kind leaves out the files' own text.
TEST(FindWords, FiltersTheDocuments) {
  World w;
  auto out = w.run({.about = "retry backoff", .kinds = {core::SymbolKind::class_}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(lines_of(out.text).size(), 2u) << out.text;
  EXPECT_GT(line_with(out.text, "net/dialer.h:"), 0) << out.text;
  out = w.run({.about = "retry", .paths = {"third_party"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(line_with(out.text, "net/"), -1) << out.text;
  EXPECT_GT(line_with(out.text, "third_party/lib/pause.c"), 0) << out.text;
  out = w.run({.about = "retrying", .languages = {core::Language::markdown}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(lines_of(out.text)[0], "1 match for \"retrying\"") << out.text;
}

TEST(FindWords, RefusesWordsThatLeaveNoTerm) {
  World w;
  const auto out = w.run({.about = "the of a"});
  EXPECT_FALSE(out.ok);
  EXPECT_EQ(out.error, "\"the of a\" has no word to search by");
}

// A name of more than one word is words; a name that finds nothing is looked for as a word.
TEST(FindWords, TakesANameItCannotFindAsWords) {
  World w;
  EXPECT_EQ(w.run({.name = "retry backoff"}).text, w.run({.about = "retry backoff"}).text);
  const auto out = w.run({.name = "doubles"});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(lines_of(out.text)[0].rfind("no definition named doubles; the nearest by words, not by the name: ", 0), 0u) << out.text;
  EXPECT_GT(line_with(out.text, "net/dialer.cpp:4"), 0) << out.text;
  const auto none = w.run({.name = "zzqqx"});
  EXPECT_EQ(none.text, "no definition named zzqqx\n");
}

// The design: the fallback takes only definitions holding every word of the name, so a name
// with one known piece and one unknown finds nothing.
TEST(FindWords, AFallbackNeedsEveryWordOfTheName) {
  World w;
  const auto none = w.run({.name = "DoublesZzqqx"});
  ASSERT_TRUE(none.ok) << none.error;
  EXPECT_EQ(none.text, "no definition named DoublesZzqqx\n");
  const auto about = w.run({.about = "doubles zzqqx"});  // asked for by words, every match stays
  EXPECT_GT(line_with(about.text, "net/dialer.cpp:4"), 0) << about.text;
}

// The design: every piece of the name counts, so a name with a piece the index never holds (a stop
// word, as in NoSuchThingAnywhere) finds nothing, though its other pieces are held.
TEST(FindWords, AFallbackCountsThePiecesTheIndexDrops) {
  World w;
  EXPECT_EQ(w.run({.name = "NoSuchDialer"}).text, "no definition named NoSuchDialer\n");
}

// The design: a name means code, so the fallback passes over prose headings that hold its words.
TEST(FindWords, AFallbackTakesNoHeading) {
  World w;
  const auto named = w.run({.name = "RetryingWaits"});
  EXPECT_GT(line_with(named.text, "net/dialer.h:"), 0) << named.text;
  EXPECT_EQ(named.text.find("docs/network.md"), std::string::npos) << named.text;
  EXPECT_GT(line_with(w.run({.about = "retrying waits"}).text, "docs/network.md:"), 0);
}

// With no name and no words, find lists what the filters pass; a language alone is too wide.
TEST(FindWords, ListsTheDefinitionsTheFiltersPass) {
  World w;
  const auto out = w.run({.kinds = {core::SymbolKind::class_}, .paths = {"net"}});
  ASSERT_TRUE(out.ok) << out.error;
  EXPECT_EQ(lines_of(out.text)[0], "1 definition of kind class in net") << out.text;
  EXPECT_EQ(lines_of(out.text)[1], "net/dialer.h") << out.text;
  EXPECT_EQ(out.definitions, 1u);
  const auto both = w.run({.kinds = {core::SymbolKind::function, core::SymbolKind::method}, .paths = {"net/dialer.cpp", "net/socket.cpp"}});
  EXPECT_EQ(lines_of(both.text)[0], "2 definitions of kind function or method in net/dialer.cpp or net/socket.cpp") << both.text;
  const auto wide = w.run({.languages = {core::Language::cpp}});
  EXPECT_FALSE(wide.ok);
  EXPECT_EQ(wide.error, "find needs a kind or a path to list by; a language alone lists too much");
  const auto nothing = w.run({});
  EXPECT_FALSE(nothing.ok);
  EXPECT_EQ(nothing.error, "find needs a name, words, a kind or a path");
}

}  // namespace
}  // namespace argus::query

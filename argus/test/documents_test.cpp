//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/documents.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace argus::index {
namespace {

core::Symbol symbol(core::SymbolKind kind, std::string name, std::string qualified, core::Span span, std::int32_t parent = -1, core::Span doc = {}) {
  core::Symbol s;
  s.kind = kind;
  s.name = std::move(name);
  s.qualified = std::move(qualified);
  s.span = span;
  s.doc = doc;
  s.parent = parent;
  return s;
}

std::string shown(const std::vector<core::TermCount>& terms) {
  std::string out;
  for (const core::TermCount& t : terms) out += t.term + "/" + std::to_string(t.symbol) + "=" + std::to_string(t.count) + " ";
  return out;
}

constexpr std::string_view kDialer =
    "// Dialing peers.\n"
    "namespace net {\n"
    "// Backs off between retries.\n"
    "class Dialer {\n"
    " public:\n"
    "  // Grows with each attempt.\n"
    "  int next_delay(int attempt) { return attempt * 2; }\n"
    "};\n"
    "}\n";

std::vector<core::Symbol> dialer_symbols() {
  using core::SymbolKind;
  return {symbol(SymbolKind::namespace_, "net", "net", {2, 9}), symbol(SymbolKind::class_, "Dialer", "net::Dialer", {4, 8}, 0, {3, 3}),
          symbol(SymbolKind::method, "next_delay", "net::Dialer::next_delay", {7, 7}, 1, {6, 6})};
}

// The design's weights: 1 in the body, 3 in the comment above, 8 for the own name, 2 for each
// scope; the namespace is no document, so its lines are the file's, with the file's name and its
// directories'.
TEST(Documents, GivesEachLineToTheInnermostDefinition) {
  EXPECT_EQ(shown(term_counts("net/retry/dialer.cpp", kDialer, dialer_symbols())),
            "attempt/2=5 back/1=3 between/1=3 class/1=1 delay/2=9 dial/-1=1 dialer/1=9 dialer/2=2 dialer/-1=8 grow/2=3 net/1=2 net/2=2 net/-1=3 next/2=9 "
            "off/1=3 peer/-1=1 retry/1=3 retry/-1=2 ");
}

// Text with no definitions is the file's own; a file at the root has no directory.
TEST(Documents, GivesTextWithoutDefinitionsToTheFile) {
  EXPECT_EQ(shown(term_counts("NOTES.md", "Plain words, plain words.\n", {})), "not/-1=8 plain/-1=2 word/-1=2 ");
  EXPECT_EQ(shown(term_counts("src/io/b", "", {})), "io/-1=2 src/-1=2 ");
}

// A definition out of its scope's body takes the scopes from its qualified name; one whose span
// runs past the end of the text, or is not sound, takes nothing it cannot hold.
TEST(Documents, TakesTheScopesFromTheQualifiedName) {
  const std::vector<core::Symbol> symbols = {symbol(core::SymbolKind::method, "open", "net::Session::open", {1, 1}),
                                             symbol(core::SymbolKind::function, "late", "late", {5, 9}), symbol(core::SymbolKind::function, "", "", {1, 1})};
  EXPECT_EQ(shown(term_counts("s.cpp", "void Session::open() {}\nx\n", symbols)), "lat/1=8 net/0=2 open/0=9 session/0=3 ");
}

}  // namespace
}  // namespace argus::index

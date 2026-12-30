//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/documents.h"

#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "argus/text/terms.h"

namespace argus::index {

namespace {

// The file's own text sorts after its definitions, as its document lies after theirs.
constexpr std::int64_t kOwnText = std::numeric_limits<std::int64_t>::max();

bool document(const core::Symbol& s) {
  return s.kind != core::SymbolKind::namespace_ && s.kind != core::SymbolKind::module && !s.name.empty() && !s.qualified.empty() && s.span.first_line >= 1 &&
         s.span.first_line <= s.span.last_line;
}

bool has_doc(const core::Symbol& s) { return s.doc.first_line >= 1 && s.doc.first_line <= s.doc.last_line && s.doc.last_line < s.span.first_line; }

std::set<std::string> distinct_terms(std::string_view text) {
  std::set<std::string> out;
  text::for_each_term(text, [&](std::string_view term) { out.emplace(term); });
  return out;
}

}  // namespace

std::vector<core::TermCount> term_counts(std::string_view path, std::string_view bytes, const std::vector<core::Symbol>& symbols) {
  std::map<std::pair<std::string, std::int64_t>, std::uint64_t> counted;
  const auto add = [&](std::string_view term, std::int64_t owner, std::uint32_t weight) { counted[{std::string(term), owner}] += weight; };

  std::vector<std::string_view> lines;
  for (std::size_t at = 0; at < bytes.size();) {
    const std::size_t end = std::min(bytes.find('\n', at), bytes.size());
    lines.push_back(bytes.substr(at, end - at));
    at = end + 1;
  }

  // Each line's owner: the definitions are laid down widest first, so the innermost is the last
  // to claim a line; a definition's extent runs from the comment above it to its end.
  std::vector<std::size_t> order;
  for (std::size_t i = 0; i < symbols.size(); ++i) {
    if (document(symbols[i])) order.push_back(i);
  }
  const auto first_of = [&](const core::Symbol& s) { return has_doc(s) ? s.doc.first_line : s.span.first_line; };
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    return symbols[a].span.last_line - first_of(symbols[a]) > symbols[b].span.last_line - first_of(symbols[b]);
  });
  std::vector<std::int64_t> owner(lines.size(), kOwnText);
  for (const std::size_t i : order) {
    const core::Symbol& s = symbols[i];
    const std::size_t last = std::min<std::size_t>(s.span.last_line, lines.size());
    for (std::size_t line = first_of(s); line <= last; ++line) owner[line - 1] = static_cast<std::int64_t>(i);
  }
  for (std::size_t line = 0; line < lines.size(); ++line) {
    std::uint32_t weight = kBodyWeight;
    if (owner[line] != kOwnText) {
      const core::Symbol& s = symbols[static_cast<std::size_t>(owner[line])];
      if (has_doc(s) && line + 1 < s.span.first_line) weight = kCommentWeight;
    }
    text::for_each_term(lines[line], [&](std::string_view term) { add(term, owner[line], weight); });
  }

  for (const std::size_t i : order) {
    const core::Symbol& s = symbols[i];
    const auto owner_of = static_cast<std::int64_t>(i);
    for (const std::string& term : distinct_terms(s.name)) add(term, owner_of, kNameWeight);
    if (s.qualified.size() > s.name.size() && std::string_view(s.qualified).ends_with(s.name)) {
      for (const std::string& term : distinct_terms(std::string_view(s.qualified).substr(0, s.qualified.size() - s.name.size()))) {
        add(term, owner_of, kScopeWeight);
      }
    }
  }

  const std::size_t slash = path.rfind('/');
  std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
  const std::size_t dot = name.rfind('.');
  if (dot != std::string_view::npos && dot > 0) name = name.substr(0, dot);
  for (const std::string& term : distinct_terms(name)) add(term, kOwnText, kNameWeight);
  if (slash != std::string_view::npos) {
    std::string_view directories = path.substr(0, slash);
    for (std::size_t at = 0; at <= directories.size();) {
      const std::size_t end = std::min(directories.find('/', at), directories.size());
      for (const std::string& term : distinct_terms(directories.substr(at, end - at))) add(term, kOwnText, kScopeWeight);
      at = end + 1;
    }
  }

  std::vector<core::TermCount> out;
  out.reserve(counted.size());
  for (const auto& [key, count] : counted) {
    out.push_back(core::TermCount{key.first, key.second == kOwnText ? -1 : static_cast<std::int32_t>(key.second),
                                  static_cast<std::uint32_t>(std::min<std::uint64_t>(count, std::numeric_limits<std::uint32_t>::max()))});
  }
  return out;
}

}  // namespace argus::index

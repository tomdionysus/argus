//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/find.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <unordered_map>

#include "argus/core/classify.h"
#include "argus/core/text.h"
#include "argus/query/grep.h"
#include "argus/text/terms.h"

namespace argus::query {

namespace {

using Located = store::Snapshot::Located;

std::string fold(std::string_view s) { return core::folded(s); }

bool ends_with_folded(std::string_view text, std::string_view folded_tail) {
  return text.size() >= folded_tail.size() && fold(text.substr(text.size() - folded_tail.size())) == folded_tail;
}

// How closely `name` holds the letters of `wanted` in order, lower being closer; nothing if it
// does not hold them. Both are folded.
std::optional<std::size_t> closeness(std::string_view name, std::string_view wanted) {
  std::size_t at = 0;
  std::size_t breaks = 0;
  std::size_t last = std::string_view::npos;
  for (std::size_t i = 0; i < name.size() && at < wanted.size(); ++i) {
    if (name[i] != wanted[at]) continue;
    if (last != std::string_view::npos && i != last + 1) ++breaks;
    last = i;
    ++at;
  }
  if (at < wanted.size()) return std::nullopt;
  return name.size() - wanted.size() + 3 * breaks;
}

std::string plural(std::size_t n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

std::string span_of(const core::Span& span) {
  if (span.first_line == span.last_line) return std::to_string(span.first_line);
  return std::to_string(span.first_line) + "-" + std::to_string(span.last_line);
}

// A name as its scope, folded, with its last separator, and its last part.
std::pair<std::string, std::string> split_scope(std::string_view name) {
  const std::string_view leaf = last_part(name);
  return {fold(name.substr(0, name.size() - leaf.size())), std::string(leaf)};
}

// Whether a symbol's qualified name ends with its name preceded by the folded scope.
bool in_scope(const store::SymbolRecord& symbol, std::string_view scope) {
  if (scope.empty()) return true;
  const std::string_view q = symbol.qualified;
  if (q.size() < symbol.name.size() || q.substr(q.size() - symbol.name.size()) != symbol.name) return false;
  return ends_with_folded(q.substr(0, q.size() - symbol.name.size()), scope);
}

struct Hit {
  const Located* file = nullptr;
  store::SymbolRecord symbol;
  std::size_t closeness = 0;
  core::Origin origin = core::Origin::own;
};

enum class Tier { exact, prefix, close, listing };

// A definition as find shows it: its signature, and its qualified name where that does not say it.
std::string described(const store::SymbolRecord& symbol) {
  if (symbol.signature.empty()) return std::string(symbol.qualified);
  std::string text(symbol.signature);
  if (symbol.qualified != symbol.name && symbol.signature.find(symbol.qualified) == std::string_view::npos) text += "  (" + std::string(symbol.qualified) + ")";
  return text;
}

std::string either(const std::vector<std::string>& items, std::string_view quote = "") {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i) out += (i == 0 ? "" : " or ") + std::string(quote) + items[i] + std::string(quote);
  return out;
}

// BM25's constants, and the share of the best score a hit must reach to be listed.
constexpr double kK1 = 1.2;
constexpr double kB = 0.75;
constexpr double kFloor = 0.3;

// The design's "find, by words": the documents ranked by BM25 over the weighted counts, each score
// times the share of the query's terms it holds; the statistics are the live files', the filters
// choose among the documents.
FindOutcome by_words(const store::Snapshot& snapshot, const FindRequest& request, const std::string& about, const std::string& lead,
                     const std::function<bool(const Located&)>& passes, bool every_word = false) {
  FindOutcome out;
  std::set<std::string> wanted;
  text::for_each_term(about, [&](std::string_view term) { wanted.emplace(term); });
  if (wanted.empty()) {
    out.error = "\"" + about + "\" has no word to search by";
    return out;
  }
  const auto live = snapshot.live_by_index();
  const auto& segments = snapshot.segments();
  const auto file_of = [&](std::size_t s, std::uint32_t document) -> const Located* {
    const store::SegmentReader& reader = segments[s];
    const std::size_t index = document < reader.symbol_count() ? reader.symbol(document).file : document - reader.symbol_count();
    return index < live[s].size() ? live[s][index] : nullptr;
  };
  double documents = 0;
  double total_length = 0;
  for (std::size_t s = 0; s < segments.size(); ++s) {
    for (std::size_t d = 0; d < segments[s].document_count(); ++d) {
      const std::uint32_t length = segments[s].document_length(d);
      if (length == 0 || file_of(s, static_cast<std::uint32_t>(d)) == nullptr) continue;
      documents += 1;
      total_length += length;
    }
  }
  const double average = documents > 0 ? total_length / documents : 1;
  struct Scored {
    double score = 0;
    std::size_t held = 0;
  };
  std::map<std::pair<std::size_t, std::uint32_t>, Scored> scored;
  std::set<std::string> held_anywhere;
  for (const std::string& term : wanted) {
    std::vector<std::pair<std::size_t, store::TermPosting>> postings;
    for (std::size_t s = 0; s < segments.size(); ++s) {
      for (const store::TermPosting& p : segments[s].term_postings(term)) {
        if (file_of(s, p.document) != nullptr) postings.emplace_back(s, p);
      }
    }
    if (postings.empty()) continue;
    held_anywhere.insert(term);
    const double df = static_cast<double>(postings.size());
    const double idf = std::log(1 + (documents - df + 0.5) / (df + 0.5));
    for (const auto& [s, p] : postings) {
      const double tf = p.count;
      const double norm = 1 - kB + kB * segments[s].document_length(p.document) / average;
      Scored& entry = scored[{s, p.document}];
      entry.score += idf * tf * (kK1 + 1) / (tf + kK1 * norm);
      entry.held += 1;
    }
  }

  struct Match {
    const Located* file = nullptr;
    std::optional<store::SymbolRecord> symbol;
    double score = 0;
    core::Origin origin = core::Origin::own;
  };
  std::vector<Match> matches;
  for (const auto& [key, entry] : scored) {
    const auto [s, document] = key;
    const Located* file = file_of(s, document);
    // A name taken as words wants a definition in code that holds all of them: never a file, a part or a heading.
    if (every_word && (entry.held < wanted.size() || document >= segments[s].symbol_count() || segments[s].symbol(document).kind == core::SymbolKind::heading))
      continue;
    if (!passes(*file)) continue;
    Match m{file, std::nullopt, entry.score * static_cast<double>(entry.held) / static_cast<double>(wanted.size()), core::origin(file->record.path)};
    if (document < segments[s].symbol_count()) {
      m.symbol = segments[s].symbol(document);
      if (!request.kinds.empty() && std::find(request.kinds.begin(), request.kinds.end(), m.symbol->kind) == request.kinds.end()) continue;
    } else if (!request.kinds.empty()) {
      continue;
    }
    matches.push_back(std::move(m));
  }
  double best = 0;
  for (const Match& m : matches) best = std::max(best, m.score);
  const auto weak = std::partition(matches.begin(), matches.end(), [&](const Match& m) { return m.score >= kFloor * best; });
  const std::size_t weaker = static_cast<std::size_t>(matches.end() - weak);
  matches.erase(weak, matches.end());
  std::sort(matches.begin(), matches.end(), [](const Match& a, const Match& b) {
    if (a.origin != b.origin) return a.origin < b.origin;
    if (a.score != b.score) return a.score > b.score;
    if (a.file->record.path != b.file->record.path) return a.file->record.path < b.file->record.path;
    return (a.symbol ? a.symbol->span.first_line : 0) < (b.symbol ? b.symbol->span.first_line : 0);
  });

  // The words of the query that no live document holds, as they were written.
  std::vector<std::string> missing;
  for (std::size_t at = 0; at < about.size();) {
    const std::size_t start = about.find_first_not_of(" \t\n", at);
    if (start == std::string::npos) break;
    const std::size_t end = std::min(about.find_first_of(" \t\n", start), about.size());
    const std::string word = about.substr(start, end - start);
    const auto terms = text::terms(word);
    if (!terms.empty() && std::none_of(terms.begin(), terms.end(), [&](const std::string& t) { return held_anywhere.count(t) != 0; })) missing.push_back(word);
    at = end;
  }

  std::string heading = matches.empty() ? "no match for \"" + about + "\"" : plural(matches.size(), "match", "matches") + " for \"" + about + "\"";
  if (weaker > 0) heading += "; " + std::to_string(weaker) + " weaker left out";
  if (!missing.empty()) heading += "; nothing has " + either(missing, "\"");
  core::Answer answer(request.budget);
  answer.line(lead + heading, 0);
  for (const Match& m : matches) {
    std::string line(m.file->record.path);
    if (m.symbol) line += ":" + span_of(m.symbol->span) + "  " + described(*m.symbol);
    answer.line(line, 1, m.origin);
  }
  out.ok = true;
  out.definitions = matches.size();
  out.text = answer.finish("more words, a kind, a language or a path");
  return out;
}

}  // namespace

FindOutcome find(const store::Snapshot& snapshot, const FindRequest& request) {
  FindOutcome out;
  const std::function<bool(const Located&)> passes = [&](const Located& file) {
    if (!request.languages.empty() && std::find(request.languages.begin(), request.languages.end(), file.record.language) == request.languages.end())
      return false;
    if (request.paths.empty()) return true;
    return std::any_of(request.paths.begin(), request.paths.end(), [&](const std::string& p) { return path_matches(p, file.record.path); });
  };
  if (!request.about.empty()) return by_words(snapshot, request, request.about, "", passes);
  if (request.name.find_first_of(" \t\n") != std::string::npos) return by_words(snapshot, request, request.name, "", passes);
  const bool listing = request.name.empty();
  if (listing && request.kinds.empty() && request.paths.empty()) {
    out.error =
        request.languages.empty() ? "find needs a name, words, a kind or a path" : "find needs a kind or a path to list by; a language alone lists too much";
    return out;
  }
  std::string wanted = request.name;
  const bool prefix_only = !wanted.empty() && wanted.back() == '*';
  if (prefix_only) wanted.pop_back();
  if (wanted.empty() && !listing) {
    out.error = "find needs a name";
    return out;
  }
  const bool path_like = wanted.find('/') != std::string::npos;
  const auto [scope, leaf] = split_scope(wanted);

  // The files first: whose name or stem is the name, or begins with it when that was asked; a
  // name with a '/' is a path's tail.
  std::vector<const Located*> found_files;
  const std::string folded = fold(wanted);
  for (const Located* file : snapshot.files()) {
    if (listing || !passes(*file)) continue;
    const std::string_view path = file->record.path;
    const std::string_view base = path.substr(path.rfind('/') == std::string_view::npos ? 0 : path.rfind('/') + 1);
    const std::string_view stem = base.substr(0, base.find('.'));
    bool hit = false;
    if (path_like) {
      hit = prefix_only ? fold(path).find(folded) != std::string::npos : ends_with_folded(path, folded);
    } else if (prefix_only) {
      hit = fold(base).starts_with(folded);
    } else {
      hit = fold(base) == folded || fold(stem) == folded;
    }
    if (hit) found_files.push_back(file);
  }
  out.files = found_files.size();
  std::stable_sort(found_files.begin(), found_files.end(),
                   [](const Located* a, const Located* b) { return core::origin(a->record.path) < core::origin(b->record.path); });

  std::vector<Hit> hits;
  Tier tier = listing ? Tier::listing : prefix_only ? Tier::prefix : Tier::exact;
  const auto live = snapshot.live_by_index();
  const auto admit = [&](std::size_t segment, const store::SymbolRecord& symbol) -> const Located* {
    const Located* file = symbol.file < live[segment].size() ? live[segment][symbol.file] : nullptr;
    if (file == nullptr || !passes(*file)) return nullptr;
    if (!request.kinds.empty() && std::find(request.kinds.begin(), request.kinds.end(), symbol.kind) == request.kinds.end()) return nullptr;
    return in_scope(symbol, scope) ? file : nullptr;
  };
  if (listing) {
    for (std::size_t s = 0; s < snapshot.segments().size(); ++s) {
      const store::SegmentReader& reader = snapshot.segments()[s];
      for (std::size_t i = 0; i < reader.symbol_count(); ++i) {
        const store::SymbolRecord symbol = reader.symbol(i);
        if (const Located* file = admit(s, symbol)) hits.push_back({file, symbol, 0});
      }
    }
  }
  if (!listing && !path_like && !leaf.empty()) {
    const auto by_name = [&](bool prefix) {
      for (std::size_t s = 0; s < snapshot.segments().size(); ++s) {
        const store::SegmentReader& reader = snapshot.segments()[s];
        for (const std::uint32_t i : reader.named(leaf, prefix)) {
          const store::SymbolRecord symbol = reader.symbol(i);
          if (const Located* file = admit(s, symbol)) hits.push_back({file, symbol, 0});
        }
      }
    };
    by_name(prefix_only);
    if (hits.empty() && !prefix_only) {
      tier = Tier::prefix;
      by_name(true);
    }
    if (hits.empty() && !prefix_only && found_files.empty()) {
      tier = Tier::close;
      const std::string folded_leaf = fold(leaf);
      for (std::size_t s = 0; s < snapshot.segments().size(); ++s) {
        const store::SegmentReader& reader = snapshot.segments()[s];
        for (std::size_t i = 0; i < reader.symbol_count(); ++i) {
          const store::SymbolRecord symbol = reader.symbol(i);
          const auto close = closeness(fold(symbol.name), folded_leaf);
          if (!close) continue;
          if (const Located* file = admit(s, symbol)) hits.push_back({file, symbol, *close});
        }
      }
    }
  }
  out.definitions = hits.size();
  // A name that finds nothing at all is looked for as a word.
  if (!listing && !path_like && !prefix_only && scope.empty() && hits.empty() && found_files.empty() && text::every_piece_a_term(wanted)) {
    FindOutcome words = by_words(snapshot, request, wanted, "no definition named " + wanted + "; the nearest by words, not by the name: ", passes, true);
    if (words.ok && words.definitions > 0) return words;
  }

  // Grouped by file: the project's own first, then its tests, then vendored code, each in path
  // order; close matches by each file's closest first.
  std::map<std::string_view, std::size_t> best;
  for (Hit& h : hits) {
    h.origin = core::origin(h.file->record.path);
    auto [it, fresh] = best.emplace(h.file->record.path, h.closeness);
    if (!fresh) it->second = std::min(it->second, h.closeness);
  }
  std::sort(hits.begin(), hits.end(), [&](const Hit& a, const Hit& b) {
    const std::string_view pa = a.file->record.path;
    const std::string_view pb = b.file->record.path;
    if (tier == Tier::close && best[pa] != best[pb]) return best[pa] < best[pb];
    if (a.origin != b.origin) return a.origin < b.origin;
    if (pa != pb) return pa < pb;
    return a.symbol.span.first_line < b.symbol.span.first_line;
  });

  std::string heading;
  if (listing) {
    std::vector<std::string> kinds;
    for (const core::SymbolKind k : request.kinds) kinds.emplace_back(core::symbol_kind_name(k));
    heading = plural(hits.size(), "definition", "definitions");
    if (!kinds.empty()) heading += " of kind " + either(kinds);
    if (!request.paths.empty()) heading += " in " + either(request.paths);
  } else if (path_like) {
    heading = out.files == 0 ? "no file matching " + wanted : plural(out.files, "file", "files") + " matching " + wanted;
  } else {
    const std::size_t n = hits.size();
    if (n == 0) {
      heading = std::string("no definition ") + (prefix_only ? "beginning with " : "named ") + wanted;
    } else if (tier == Tier::exact) {
      heading = plural(n, "definition", "definitions") + " named " + wanted;
    } else if (prefix_only) {
      heading = plural(n, "definition", "definitions") + " beginning with " + wanted;
    } else if (tier == Tier::prefix) {
      out.fallback = true;
      heading = "no definition named " + wanted + "; " + std::to_string(n) + " beginning with it";
    } else {
      out.fallback = true;
      heading = "no definition named or beginning with " + wanted + "; " + plural(n, "close match", "close matches");
    }
    if (out.files > 0) heading += ", " + plural(out.files, "file", "files");
  }

  core::Answer answer(request.budget);
  answer.line(heading, 0);
  std::size_t width = 0;
  for (const Hit& h : hits) width = std::max(width, span_of(h.symbol.span).size());
  std::string_view current;
  for (const Hit& h : hits) {
    if (h.file->record.path != current) {
      current = h.file->record.path;
      answer.line(current, 0);
    }
    const std::string span = span_of(h.symbol.span);
    answer.line("  " + span + std::string(width - span.size() + 2, ' ') + described(h.symbol), 1, h.origin);
  }
  if (!found_files.empty()) {
    if (!path_like || !hits.empty()) answer.line("files", 0);
    for (const Located* file : found_files) answer.line("  " + std::string(file->record.path), 1, core::origin(file->record.path));
  }
  out.ok = true;
  out.text = answer.finish("a scope, a kind, a language or a path");
  return out;
}

std::string_view last_part(std::string_view name) {
  const std::size_t colons = name.rfind("::");
  const std::size_t dot = name.rfind('.');
  std::size_t leaf_at = 0;
  if (colons != std::string_view::npos) leaf_at = colons + 2;
  if (dot != std::string_view::npos && dot + 1 > leaf_at) leaf_at = dot + 1;
  return name.substr(leaf_at);
}

std::vector<Definition> definitions_named(const store::Snapshot& snapshot, std::string_view name) {
  std::vector<Definition> out;
  const auto [scope, leaf] = split_scope(name);
  if (leaf.empty()) return out;
  const auto live = snapshot.live_by_index();
  for (std::size_t s = 0; s < snapshot.segments().size(); ++s) {
    const store::SegmentReader& reader = snapshot.segments()[s];
    for (const std::uint32_t i : reader.named(leaf, false)) {
      const store::SymbolRecord symbol = reader.symbol(i);
      const Located* file = symbol.file < live[s].size() ? live[s][symbol.file] : nullptr;
      if (file != nullptr && in_scope(symbol, scope)) out.push_back({file, symbol});
    }
  }
  return out;
}

}  // namespace argus::query

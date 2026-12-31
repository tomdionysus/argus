//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/brief.h"

#include <algorithm>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "argus/core/classify.h"
#include "argus/core/text.h"
#include "argus/query/find.h"
#include "argus/query/grep.h"
#include "argus/query/refs.h"
#include "argus/query/resolve.h"

namespace argus::query {

namespace {

constexpr std::size_t max_places = 3;   // places named in the heading
constexpr std::size_t max_comment = 4;  // lines of the comment given
constexpr std::size_t max_labels = 8;   // enclosing definitions named for one file

std::string plural(std::size_t n, std::string_view one, std::string_view many) { return std::to_string(n) + " " + std::string(n == 1 ? one : many); }

std::string span_text(const core::Span& span) {
  return std::to_string(span.first_line) + (span.last_line != span.first_line ? "-" + std::to_string(span.last_line) : std::string());
}

std::string place_of(const Definition& d) { return std::string(d.file->record.path) + ":" + span_text(d.symbol.span); }

bool callable(core::SymbolKind kind) { return kind == core::SymbolKind::function || kind == core::SymbolKind::method || kind == core::SymbolKind::macro; }

struct Row {
  std::string text;
  std::size_t results = 1;
};

// One part of the answer after its head: a heading, its rows, and what to say when they are cut.
struct Section {
  std::string heading;
  std::vector<Row> rows;
  std::string_view cut;  // how to see what was left out

  // What ends it when it is cut; with nothing shown the heading's count is not said again.
  std::string note(std::size_t omitted, bool any_shown = true) const {
    return "  ... " + (any_shown ? std::to_string(omitted) + " more " : std::string()) + "not shown; " + std::string(cut);
  }
  std::size_t results() const {
    return std::accumulate(rows.begin(), rows.end(), std::size_t{0}, [](std::size_t n, const Row& row) { return n + row.results; });
  }
  // The bytes it takes whole.
  std::size_t need() const {
    return std::accumulate(rows.begin(), rows.end(), heading.size() + 1, [](std::size_t n, const Row& row) { return n + row.text.size() + 1; });
  }
};

constexpr std::string_view kAskRefs = "refs lists them all, or raise budget";
constexpr std::string_view kRaise = "raise budget";

// The uses in the files of one standing: how many resolved, through a base and by name, and a
// row for each file holding resolved ones.
struct Uses {
  std::size_t counts[3] = {0, 0, 0};
  std::vector<Row> rows;
};

// `  path  label 4, 5; label 8`: the resolved lines of one file under the definitions holding
// them, in the order of their first lines.
Row row_of(Resolver& resolver, std::string_view path, const JudgedFile& file) {
  std::vector<std::uint32_t> lines = file.lines[0];
  std::sort(lines.begin(), lines.end());
  const auto& symbols = resolver.symbols(file.file);
  std::vector<std::pair<std::string, std::vector<std::uint32_t>>> held;  // by label, each line once, with how many uses in `counts`
  std::vector<std::size_t> counts;
  for (const std::uint32_t line : lines) {
    const std::string label = enclosing_label(symbols, line, true);
    auto at = std::find_if(held.begin(), held.end(), [&](const auto& h) { return h.first == label; });
    if (at == held.end()) {
      held.emplace_back(label, std::vector<std::uint32_t>{});
      counts.push_back(0);
      at = held.end() - 1;
    }
    if (at->second.empty() || at->second.back() != line) at->second.push_back(line);
    ++counts[static_cast<std::size_t>(at - held.begin())];
  }
  Row row;
  row.results = lines.size();
  row.text = "  " + std::string(path) + "  ";
  std::size_t beyond = 0;
  for (std::size_t i = 0; i < held.size(); ++i) {
    if (i >= max_labels) {
      beyond += counts[i];
      continue;
    }
    row.text += (i == 0 ? "" : "; ") + held[i].first + (held[i].first.empty() ? "" : " ");
    for (std::size_t k = 0; k < held[i].second.size(); ++k) row.text += (k == 0 ? "" : ", ") + std::to_string(held[i].second[k]);
  }
  if (beyond > 0) row.text += "; and " + std::to_string(beyond) + " more";
  return row;
}

// `5 calls; 1 more through a base; 2 more matched by name only`, or `none`.
std::string counted(const Uses& uses, bool calls, std::size_t left_out, std::string_view name, bool others) {
  const std::size_t* c = uses.counts;
  if (c[0] + c[1] + c[2] + left_out == 0) return "none";
  std::string text = c[0] > 0 ? plural(c[0], calls ? "call" : "reference", calls ? "calls" : "references") : calls ? "no calls" : "no references";
  if (c[1] > 0) text += "; " + std::to_string(c[1]) + (c[0] > 0 ? " more" : "") + " through a base";
  if (c[2] > 0) text += "; " + std::to_string(c[2]) + (c[0] + c[1] > 0 ? " more" : "") + " matched by name only";
  if (left_out > 0) {
    text += "; " + left_out_text(left_out, calls, name, others);
  }
  return text;
}

// The sections within `bytes`: each takes the lesser of its need and an equal part of what is
// left, the shortest first, so that what a short one does not need goes to the longer ones. A
// section cut short keeps room for its note, and one whose rows take no more than the note would
// is given whole.
std::string laid_out(const std::vector<Section>& sections, std::size_t bytes) {
  std::vector<std::size_t> order(sections.size());
  std::iota(order.begin(), order.end(), std::size_t{0});
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return sections[a].need() < sections[b].need(); });
  std::vector<std::size_t> share(sections.size(), 0);
  for (std::size_t k = 0; k < order.size(); ++k) {
    share[order[k]] = std::min(sections[order[k]].need(), bytes / (order.size() - k));
    bytes -= share[order[k]];
  }
  std::string out;
  for (std::size_t i = 0; i < sections.size(); ++i) {
    const Section& section = sections[i];
    out += section.heading + "\n";
    if (section.need() <= share[i] || section.need() <= section.heading.size() + 1 + section.note(0, false).size() + 1) {
      for (const Row& row : section.rows) out += row.text + "\n";
      continue;
    }
    const std::size_t all = section.results();
    std::size_t used = section.heading.size() + 1 + section.note(all).size() + 1;
    std::size_t shown = 0;
    for (const Row& row : section.rows) {
      if (used + row.text.size() + 1 > share[i]) break;
      used += row.text.size() + 1;
      shown += row.results;
      out += row.text + "\n";
    }
    out += section.note(all - shown, shown > 0) + "\n";
  }
  return out;
}

// The definitions a shared name gives, a line each, to be chosen from.
std::string listed(const BriefRequest& request, const Candidates& set, const std::vector<std::size_t>& chosen) {
  struct Line {
    std::string place;
    std::string_view kind;
    std::string_view qualified;
  };
  std::vector<Line> lines;
  std::size_t place_width = 0;
  std::size_t kind_width = 0;
  for (const std::size_t i : chosen) {
    const Definition& d = set.all[i].definitions.front();
    lines.push_back({place_of(d), core::symbol_kind_name(d.symbol.kind), set.all[i].qualified});
    place_width = std::max(place_width, lines.back().place.size());
    kind_width = std::max(kind_width, lines.back().kind.size());
  }
  std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return std::tie(a.place, a.qualified) < std::tie(b.place, b.qualified); });
  core::Answer answer(request.budget);
  answer.force(request.name + " names " + plural(chosen.size(), "definition", "definitions") + "; brief one by its scope or a path");
  for (const Line& line : lines) {
    answer.line("  " + line.place + std::string(place_width - line.place.size() + 2, ' ') + std::string(line.kind) +
                std::string(kind_width - line.kind.size() + 2, ' ') + std::string(line.qualified));
  }
  return answer.finish("a scope or a path");
}

// The signature and the comment of the first definition that has a comment, else the first's
// signature: the comment as written, cut to a few lines.
std::string described(port::Files& files, const std::string& root, const Candidate& candidate) {
  const auto with = std::find_if(candidate.definitions.begin(), candidate.definitions.end(), [](const Definition& d) { return d.symbol.doc.first_line != 0; });
  const Definition& d = with == candidate.definitions.end() ? candidate.definitions.front() : *with;
  std::string out = "  " + core::clip(d.symbol.signature, max_shown_line, " ...") + "\n";
  if (with == candidate.definitions.end()) return out;
  std::shared_ptr<const port::Mapped> mapped;
  try {
    mapped = files.map(root + "/" + std::string(d.file->record.path));
  } catch (const std::runtime_error&) {
    return out;  // gone or unreadable since it was indexed: the signature alone
  }
  if (!mapped) return out;
  const core::Span doc = d.symbol.doc;
  std::vector<std::uint32_t> wanted;
  for (std::uint32_t line = doc.first_line; line <= doc.last_line && wanted.size() < max_comment; ++line) wanted.push_back(line);
  for (const std::string_view text : lines_at(mapped->bytes(), wanted)) out += "  " + core::clip(text, max_shown_line, " ...") + "\n";
  if (doc.last_line - doc.first_line + 1 > max_comment) out += "  ...\n";
  return out;
}

}  // namespace

BriefOutcome brief(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const BriefRequest& request) {
  BriefOutcome out;
  const std::string_view name = last_part(request.name);
  if (name.empty()) {
    out.error = "brief needs a name";
    return out;
  }
  out.ok = true;
  Resolver resolver(snapshot);
  Candidates set = resolver.candidates(name);
  const auto under = [&](const Definition& d) {
    return std::any_of(request.paths.begin(), request.paths.end(), [&](const std::string& f) { return path_matches(f, d.file->record.path); });
  };
  std::vector<std::size_t> chosen;
  for (std::size_t i = 0; i < set.all.size(); ++i) {
    const Candidate& c = set.all[i];
    if (request.name.size() != name.size() && !ends_scoped(c.qualified, request.name)) continue;
    if (!request.paths.empty() && std::none_of(c.definitions.begin(), c.definitions.end(), under)) continue;
    chosen.push_back(i);
  }
  if (chosen.empty()) {
    std::string miss = request.paths.empty() && request.name.size() != name.size() ? scoped_miss(snapshot, resolver, request.name, name) : std::string();
    out.text = miss.empty() ? "no definition named " + request.name + "\n" : std::move(miss);
    return out;
  }

  // A type and its own constructors are one definition: the type, with all of them as targets.
  std::size_t primary = chosen.front();
  if (chosen.size() > 1) {
    std::vector<std::size_t> types;
    for (const std::size_t i : chosen) {
      if (core::is_scope(set.all[i].definitions.front().symbol.kind)) types.push_back(i);
    }
    const bool one = types.size() == 1 && std::all_of(chosen.begin(), chosen.end(),
                                                      [&](std::size_t i) { return i == types[0] || set.all[i].scope == clean(set.all[types[0]].qualified); });
    if (!one) {
      out.definitions = chosen.size();
      out.text = listed(request, set, chosen);
      return out;
    }
    primary = types[0];
  }
  out.definitions = 1;
  Candidate candidate = set.all[primary];  // a copy: judging adds to the set
  // A path given chooses among the definitions that share the name: those under it lead.
  if (!request.paths.empty()) std::stable_partition(candidate.definitions.begin(), candidate.definitions.end(), under);
  const core::SymbolKind kind = candidate.definitions.front().symbol.kind;
  const bool calls = callable(kind);

  std::string head = std::string(candidate.qualified) + "  " + std::string(core::symbol_kind_name(kind)) + "  ";
  for (std::size_t i = 0; i < candidate.definitions.size() && i < max_places; ++i) head += (i == 0 ? "" : ", ") + place_of(candidate.definitions[i]);
  if (candidate.definitions.size() > max_places) head += ", ...";
  if (const std::size_t n = overloads(candidate); n > 1) head += "  (" + std::to_string(n) + " overloads, not told apart)";
  head += "\n" + described(files, root, candidate);

  // The uses, judged as refs judges them, the tests apart; in each the project's own code first.
  const Judged judged = judged_uses(snapshot, resolver, set, chosen, name, calls, {});
  Uses outside;
  Uses tests;
  std::vector<std::pair<core::Origin, std::string_view>> paths;
  for (const auto& [path, file] : judged.files) paths.emplace_back(core::origin(path), path);
  std::sort(paths.begin(), paths.end());
  for (const auto& [origin, path] : paths) {
    const JudgedFile& file = judged.files.at(path);
    Uses& uses = origin == core::Origin::test ? tests : outside;
    for (std::size_t group = 0; group < 3; ++group) uses.counts[group] += file.lines[group].size();
    if (!file.lines[0].empty()) uses.rows.push_back(row_of(resolver, path, file));
  }

  // Said when the tests have uses, so that the count is not read against refs', which has them.
  const bool tested = tests.counts[0] + tests.counts[1] + tests.counts[2] > 0;
  const char* title = tested ? (calls ? "callers outside the tests: " : "used outside the tests: ") : (calls ? "callers: " : "used in: ");
  std::vector<Section> sections;
  sections.push_back({title + counted(outside, calls, judged.left_out, name, set.all.size() > 1), std::move(outside.rows), kAskRefs});

  if (calls) {
    // Merged overloads each keep their own calls, under their own place; otherwise one section.
    const bool apart = overloads(candidate) > 1;
    const auto flush = [&](std::string heading, std::vector<std::pair<std::string, std::string>>& rows) {
      std::size_t width = 0;
      for (const auto& row : rows) width = std::max(width, row.first.size());
      // Names the index does not define fold to one closing line, as in refs.
      std::string unknown;
      if (std::count_if(rows.begin(), rows.end(), [](const auto& row) { return row.second == kNotDefined; }) > 1) {
        for (const auto& [callee, place] : rows) {
          if (place == kNotDefined) unknown += (unknown.empty() ? "" : ", ") + callee;
        }
        std::erase_if(rows, [](const auto& row) { return row.second == kNotDefined; });
        width = 0;
        for (const auto& row : rows) width = std::max(width, row.first.size());
      }
      Section section{std::move(heading), {}, kAskRefs};
      for (const auto& [callee, place] : rows) section.rows.push_back({"  " + callee + std::string(width - callee.size() + 2, ' ') + place});
      if (!unknown.empty()) section.rows.push_back({"  " + std::string(kNotDefined) + ": " + unknown});
      if (!section.rows.empty()) sections.push_back(std::move(section));
      rows.clear();
    };
    std::vector<std::pair<std::string, std::string>> rows;  // the name and whose it is, once each
    for (const Definition& d : candidate.definitions) {
      std::size_t names = 0;
      for (CalleeRow& row : callee_rows(snapshot, resolver, d, names)) {
        std::pair<std::string, std::string> entry{std::move(row.callee), std::move(row.place)};
        if (std::find(rows.begin(), rows.end(), entry) != rows.end()) continue;
        rows.push_back(std::move(entry));
      }
      if (apart) flush("calls, in " + std::string(d.file->record.path) + ":" + std::to_string(d.symbol.span.first_line) + ":", rows);
    }
    if (!apart) flush("calls:", rows);
  }

  if (candidate.member && chosen.size() == 1) {
    Section above{"overrides:", {}, kRaise};
    Section below{"overridden in:", {}, kRaise};
    std::vector<std::tuple<std::string_view, std::uint32_t, std::string_view, bool>> found;  // path, line, qualified, whether it is below
    for (std::size_t i = 0; i < set.all.size(); ++i) {
      const Candidate& other = set.all[i];
      if (i == primary || !other.member || other.scope == candidate.scope) continue;
      const core::Language own = candidate.definitions.front().file->record.language;
      if (!std::any_of(other.definitions.begin(), other.definitions.end(), [&](const Definition& d) { return one_family(d.file->record.language, own); }))
        continue;
      const bool over = resolver.derives(candidate.scope, other.scope);
      if (!over && !resolver.derives(other.scope, candidate.scope)) continue;
      const Definition& d = other.definitions.front();
      found.emplace_back(d.file->record.path, d.symbol.span.first_line, other.qualified, !over);
    }
    std::sort(found.begin(), found.end());
    for (const auto& [path, line, qualified, is_below] : found) {
      (is_below ? below : above).rows.push_back({"  " + std::string(path) + ":" + std::to_string(line) + "  " + std::string(qualified)});
    }
    if (!above.rows.empty()) sections.push_back(std::move(above));
    if (!below.rows.empty()) sections.push_back(std::move(below));
  }

  if (core::is_scope(kind)) {
    Section section{"implemented by:", {}, kAskRefs};
    for (const Implementation& hit : implementations_of(snapshot, candidate.qualified, name, {})) {
      section.rows.push_back({"  " + std::string(hit.path) + ":" + std::to_string(hit.line) + "  " + std::string(hit.qualified)});
    }
    if (!section.rows.empty()) sections.push_back(std::move(section));
  }

  sections.push_back({"tests: " + counted(tests, calls, 0, name, false), std::move(tests.rows), kAskRefs});
  out.name_only = outside.counts[2] + tests.counts[2] > 0;

  const std::size_t limit = std::clamp<std::size_t>(request.budget, 50, core::max_budget) * 4;
  out.text = head + laid_out(sections, limit > head.size() ? limit - head.size() : 0);
  return out;
}

}  // namespace argus::query

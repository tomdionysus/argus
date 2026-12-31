//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/refs.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "argus/core/classify.h"
#include "argus/core/text.h"
#include "argus/query/find.h"
#include "argus/query/grep.h"
#include "argus/query/resolve.h"

namespace argus::query {

namespace {

using Located = store::Snapshot::Located;

constexpr std::size_t max_places = 3;      // definitions named in the heading
constexpr std::size_t groups = 3;          // resolved, through a base, matched by name only
constexpr std::size_t max_candidates = 2;  // definitions named for a call matched by name only

std::string plural(std::size_t n, std::string_view one, std::string_view many) { return std::to_string(n) + " " + std::string(n == 1 ? one : many); }

// What the heading says of the definition: its qualified name and places when the target names
// exactly one, else the bare name and why not.
std::string subject(const store::Snapshot& snapshot, const std::string& target, std::string_view name) {
  std::vector<Definition> found = definitions_named(snapshot, target);
  std::erase_if(found, [&](const Definition& d) { return d.symbol.name != name; });  // the hits match case too
  std::sort(found.begin(), found.end(), [](const Definition& a, const Definition& b) {
    return a.file->record.path != b.file->record.path ? a.file->record.path < b.file->record.path : a.symbol.span.first_line < b.symbol.span.first_line;
  });
  std::set<std::string_view> qualified;
  for (const Definition& d : found) qualified.insert(d.symbol.qualified);
  const std::string sure = ", matched by name";
  if (qualified.empty()) return std::string(name) + sure + (name.size() == target.size() ? "" : "; no definition named " + target);
  if (qualified.size() > 1) return std::string(name) + sure + "; it names " + plural(qualified.size(), "definition", "definitions");
  std::string places;
  for (std::size_t i = 0; i < found.size() && i < max_places; ++i) {
    places += (i == 0 ? "" : ", ") + std::string(found[i].file->record.path) + ":" + std::to_string(found[i].symbol.span.first_line);
  }
  if (found.size() > max_places) places += ", ...";
  std::string head = std::string(*qualified.begin()) + sure + "  (" + places + ")";
  if (name.size() != target.size()) {
    std::set<std::string_view> sharing;
    const std::vector<Definition> all = definitions_named(snapshot, name);
    for (const Definition& d : all) {
      if (d.symbol.name == name) sharing.insert(d.symbol.qualified);
    }
    sharing.erase(*qualified.begin());
    if (!sharing.empty()) head += "; " + plural(sharing.size(), "other definition has", "other definitions have") + " the name";
  }
  return head;
}

std::string span_text(const core::Span& span) {
  return std::to_string(span.first_line) + (span.last_line != span.first_line ? "-" + std::to_string(span.last_line) : std::string());
}

std::string_view directory_of(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? std::string_view() : path.substr(0, slash);
}

// `relative` from `directory`, without `.`, `..` or empty parts; nothing when it climbs above the
// root.
std::optional<std::string> joined(std::string_view directory, std::string_view relative) {
  std::vector<std::string_view> parts;
  for (const std::string_view whole : {directory, relative}) {
    std::size_t start = 0;
    while (start <= whole.size()) {
      std::size_t end = whole.find('/', start);
      if (end == std::string_view::npos) end = whole.size();
      const std::string_view part = whole.substr(start, end - start);
      if (part == "..") {
        if (parts.empty()) return std::nullopt;
        parts.pop_back();
      } else if (!part.empty() && part != ".") {
        parts.push_back(part);
      }
      start = end + 1;
    }
  }
  std::string out;
  for (const std::string_view part : parts) out += (out.empty() ? "" : "/") + std::string(part);
  return out;
}

// Whether `path` is `tail` or ends with `/` and `tail`.
bool ends_as(std::string_view path, std::string_view tail) {
  return !tail.empty() && (path == tail || (path.size() > tail.size() && path.ends_with(tail) && path[path.size() - tail.size() - 1] == '/'));
}

bool beside(std::string_view from, std::string_view target, std::string_view path) {
  const auto at = joined(directory_of(from), target);
  return at && *at == path;
}

// `target` as a path from some directory of the tree; one that climbs names none.
bool anywhere(std::string_view target, std::string_view path) {
  const auto at = joined("", target);
  return at && ends_as(path, *at);
}

bool script_resolves(std::string_view from, std::string_view target, std::string_view path) {
  if (!(target == "." || target == ".." || target.starts_with("./") || target.starts_with("../"))) return false;  // a package
  const auto base = joined(directory_of(from), target);
  if (!base) return false;
  static constexpr std::string_view kExtensions[] = {".ts", ".tsx", ".d.ts", ".js", ".jsx", ".mjs", ".cjs", ".mts", ".cts"};
  std::vector<std::string> stems{*base};
  for (const std::string_view written : {".js", ".jsx", ".mjs", ".cjs"}) {
    if (base->ends_with(written)) stems.push_back(base->substr(0, base->size() - written.size()));  // `./b.js` names `b.ts` too
  }
  for (const std::string& stem : stems) {
    if (path == stem) return true;
    for (const std::string_view extension : kExtensions) {
      if (path == stem + std::string(extension) || path == stem + "/index" + std::string(extension)) return true;
    }
  }
  return false;
}

bool python_resolves(std::string_view from, std::string_view target, std::string_view path) {
  std::size_t dots = 0;
  while (dots < target.size() && target[dots] == '.') ++dots;
  std::string rest(target.substr(dots));
  std::replace(rest.begin(), rest.end(), '.', '/');
  const auto names = [&](const std::string& base, bool exactly) {
    for (const std::string_view ending : {".py", ".pyi", "/__init__.py", "/__init__.pyi"}) {
      const std::string candidate = base.empty() ? std::string(ending.substr(1)) : base + std::string(ending);
      if (exactly ? path == candidate : ends_as(path, candidate)) return true;
    }
    return false;
  };
  if (dots == 0) return !rest.empty() && names(rest, false);
  std::optional<std::string> directory = std::string(directory_of(from));
  for (std::size_t up = 1; up < dots && directory; ++up) directory = joined(*directory, "..");
  if (!directory) return false;
  const auto base = joined(*directory, rest);
  return base && !base->empty() && names(*base, true);
}

bool rust_resolves(std::string_view from, core::RelationKind kind, std::string_view target, std::string_view path) {
  if (kind == core::RelationKind::include) {  // `mod x;`
    const std::string_view name = from.substr(from.rfind('/') == std::string_view::npos ? 0 : from.rfind('/') + 1);
    const bool root = name == "mod.rs" || name == "lib.rs" || name == "main.rs";
    const std::string_view stem = name.ends_with(".rs") ? name.substr(0, name.size() - 3) : name;
    const auto directory = root ? joined(directory_of(from), "") : joined(directory_of(from), stem);
    if (!directory) return false;
    const std::string base = (directory->empty() ? "" : *directory + "/") + std::string(target);
    return path == base + ".rs" || path == base + "/mod.rs";
  }
  std::vector<std::string_view> parts;
  for (std::size_t start = 0; start <= target.size();) {
    std::size_t end = target.find("::", start);
    if (end == std::string_view::npos) end = target.size();
    const std::string_view part = target.substr(start, end - start);
    if (!part.empty() && !(parts.empty() && (part == "crate" || part == "self" || part == "super"))) parts.push_back(part);
    start = end + 2;
  }
  std::string prefix;
  for (const std::string_view part : parts) {
    prefix += (prefix.empty() ? "" : "/") + std::string(part);
    if (ends_as(path, prefix + ".rs") || ends_as(path, prefix + "/mod.rs")) return true;
  }
  return false;
}

bool shell_resolves(std::string_view from, std::string_view target, std::string_view path) {
  if (target.empty() || target.front() == '/' || target.front() == '~') return false;
  if (target.front() == '$') {  // `$DIR/x.sh`: most often the script's own directory
    const std::size_t slash = target.find('/');
    if (slash == std::string_view::npos) return false;
    const std::string_view rest = target.substr(slash + 1);
    return beside(from, rest, path) || anywhere(rest, path);
  }
  const auto from_root = joined("", target);
  return beside(from, target, path) || (from_root && *from_root == path);
}

bool passes(const std::vector<std::string>& paths, std::string_view path) {
  return paths.empty() || std::any_of(paths.begin(), paths.end(), [&](const std::string& f) { return path_matches(f, path); });
}

// Whose a call is: the one definition it resolves to, else the overrides it reaches through a
// base, else the candidates it matches by name, else nothing the index defines.
std::string whose(Resolver& resolver, Candidates& set, const Use& use) {
  if (use.form == core::OccurrenceForm::local) return "local";  // a parameter or a local, called
  std::vector<std::size_t> resolved;
  std::vector<std::size_t> matched;
  Sure best = Sure::by_name;
  for (std::size_t i = 0; i < set.all.size(); ++i) {
    const Sure sure = resolver.judge(use, set, i);
    if (sure == Sure::by_name) matched.push_back(i);
    if (sure < Sure::related || sure < best) continue;
    if (sure > best) resolved.clear();  // the type as declared, ahead of its bases and overrides
    best = sure;
    resolved.push_back(i);
  }
  const auto place_of = [&](std::size_t i) {
    const Definition& d = set.all[i].definitions.front();
    return std::string(d.file->record.path) + ":" + std::to_string(d.symbol.span.first_line) + "  " + std::string(d.symbol.qualified);
  };
  // Through a base the call may reach any override, so even a single one is no answer.
  if (resolved.size() == 1 && best == Sure::resolved) {
    const Candidate& c = set.all[resolved[0]];
    const std::size_t n = overloads(c);
    if (n < 2) return place_of(resolved[0]);
    // Merged overloads are not told apart, so no one of them is the target; the use's own file first.
    const std::vector<const Definition*> order = overload_places(c, use.file);
    std::string text = "one of " + std::to_string(n) + " overloads: ";
    for (std::size_t k = 0; k < order.size() && k < max_candidates; ++k)
      text += (k == 0 ? "" : ", ") + std::string(order[k]->file->record.path) + ":" + std::to_string(order[k]->symbol.span.first_line);
    if (order.size() > max_candidates) text += ", and " + std::to_string(order.size() - max_candidates) + " more";
    return text + "  " + std::string(c.qualified);
  }
  const auto& some = resolved.empty() ? matched : resolved;
  if (some.empty()) return std::string(kNotDefined);
  std::string text = resolved.empty() ? "by name: " : best == Sure::related ? "through a base: " : "by name: ";
  for (std::size_t k = 0; k < some.size() && k < max_candidates; ++k) text += (k == 0 ? "" : "; ") + place_of(some[k]);
  if (some.size() > max_candidates) text += ", and " + std::to_string(some.size() - max_candidates) + " more";
  return text;
}

// What each definition of the target calls: the names called within its span, each call judged
// against the definitions of its name, with the lines and whose the calls are.
RefsOutcome callees(const store::Snapshot& snapshot, const RefsRequest& request, std::string_view name) {
  RefsOutcome out;
  out.ok = true;
  const auto definitions = definitions_of(snapshot, name, request.target);
  Resolver resolver(snapshot);
  if (definitions.empty()) {
    std::string miss = request.target.size() != name.size() ? scoped_miss(snapshot, resolver, request.target, name) : std::string();
    out.text = miss.empty() ? "no definition named " + request.target + "\n" : std::move(miss);
    return out;
  }
  core::Answer answer(request.budget);
  std::size_t blocks = 0;
  for (const Definition& d : definitions) {
    if (!passes(request.paths, d.file->record.path)) continue;
    std::size_t names = 0;
    std::vector<CalleeRow> rows = callee_rows(snapshot, resolver, d, names);
    if (rows.empty()) continue;
    // Names the index does not define, the standard library's mostly, fold to one closing line.
    std::string unknown;
    if (std::count_if(rows.begin(), rows.end(), [](const CalleeRow& row) { return row.place == kNotDefined; }) > 1) {
      for (const CalleeRow& row : rows) {
        if (row.place != kNotDefined) continue;
        unknown += (unknown.empty() ? "" : "; ") + row.callee;
        for (std::size_t i = 0; i < row.lines.size(); ++i) unknown += (i == 0 ? " " : ", ") + std::to_string(row.lines[i]);
      }
      std::erase_if(rows, [](const CalleeRow& row) { return row.place == kNotDefined; });
    }
    std::size_t name_width = 0;
    std::size_t lines_width = 0;
    std::vector<std::string> line_texts;
    for (const CalleeRow& row : rows) {
      std::string text;
      for (std::size_t i = 0; i < row.lines.size(); ++i) text += (i == 0 ? "" : ", ") + std::to_string(row.lines[i]);
      name_width = std::max(name_width, row.callee.size());
      lines_width = std::max(lines_width, text.size());
      line_texts.push_back(std::move(text));
    }
    answer.line(std::to_string(names) + (names == 1 ? " name called by " : " names called by ") + std::string(d.symbol.qualified) + "  (" +
                    std::string(d.file->record.path) + ":" + span_text(d.symbol.span) + ")",
                0);
    for (std::size_t i = 0; i < rows.size(); ++i) {
      answer.line("  " + rows[i].callee + std::string(name_width - rows[i].callee.size() + 2, ' ') + line_texts[i] +
                  std::string(lines_width - line_texts[i].size() + 2, ' ') + rows[i].place);
      ++out.hits;
    }
    if (!unknown.empty()) {
      answer.line("  " + std::string(kNotDefined) + ": " + unknown);
      ++out.hits;
    }
    ++blocks;
  }
  if (blocks == 0) {
    out.text = "no calls in " + request.target + "\n";
    return out;
  }
  out.text = answer.finish("a scoped name");
  return out;
}

// Whether a base written `written` can be the target: the same last part, and when both are
// scoped, one scope within the other.
bool names_target(std::string_view written, std::string_view target, std::string_view name) {
  if (last_part(written) != name) return false;
  if (written.size() == name.size() || target.size() == name.size()) return true;
  return ends_scoped(written, target) || ends_scoped(target, written);
}

// The types naming the target as a base or an interface: each edge's type, by file, with its
// signature, read from the index alone.
RefsOutcome implementations(const store::Snapshot& snapshot, const RefsRequest& request, std::string_view name) {
  RefsOutcome out;
  out.ok = true;
  const std::vector<Implementation> hits = implementations_of(snapshot, request.target, name, request.paths);
  if (hits.empty()) {
    out.text = "no implementations of " + request.target + "\n";
    return out;
  }
  core::Answer answer(request.budget);
  for (std::size_t begin = 0; begin < hits.size();) {
    std::size_t end = begin;
    std::size_t label_width = 0;
    while (end < hits.size() && hits[end].path == hits[begin].path) label_width = std::max(label_width, hits[end++].qualified.size());
    const std::size_t width = 2 + std::to_string(hits[end - 1].line).size();
    answer.line(std::string(hits[begin].path), 0);
    for (std::size_t k = begin; k < end; ++k) {
      const std::string number = std::to_string(hits[k].line);
      answer.line(std::string(width - number.size(), ' ') + number + "  " + std::string(hits[k].qualified) +
                      std::string(label_width - hits[k].qualified.size() + 2, ' ') + core::clip(hits[k].signature, max_shown_line, " ..."),
                  1, hits[k].origin);
      ++out.hits;
    }
    begin = end;
  }
  out.text = plural(out.hits, "implementation of ", "implementations of ") + subject(snapshot, request.target, name) + "\n" + answer.finish("a path");
  return out;
}

// The files whose includes or imports resolve to the target path, one line for each edge.
RefsOutcome includes(const store::Snapshot& snapshot, const RefsRequest& request) {
  RefsOutcome out;
  out.ok = true;
  struct Hit {
    core::Origin origin;
    std::string_view path;
    std::uint32_t line;
    std::string_view written;
  };
  std::vector<Hit> hits;
  // A path the index does not hold is no file a search path leads to: only what is written as it.
  const bool held = snapshot.find(request.target) != nullptr;
  const auto live = snapshot.live_by_index();
  for (std::size_t s = 0; s < snapshot.segments().size(); ++s) {
    const store::SegmentReader& reader = snapshot.segments()[s];
    for (std::size_t i = 0; i < reader.relation_count(); ++i) {
      const store::RelationRecord r = reader.relation(i);
      if (r.kind != core::RelationKind::include && r.kind != core::RelationKind::import) continue;
      const Located* file = r.file < live[s].size() ? live[s][r.file] : nullptr;
      if (file == nullptr || !passes(request.paths, file->record.path)) continue;
      if (held ? include_resolves(file->record.language, file->record.path, r.kind, r.target, request.target) : r.target == request.target) {
        hits.push_back({core::origin(file->record.path), file->record.path, r.line, r.target});
      }
    }
  }
  if (hits.empty()) {
    out.text = "no file includes or imports " + request.target + (held ? "" : "; it is not in the index") + "\n";
    return out;
  }
  std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return std::tie(a.origin, a.path, a.line) < std::tie(b.origin, b.path, b.line); });
  std::size_t files = 0;
  std::size_t width = 0;
  for (std::size_t k = 0; k < hits.size(); ++k) {
    files += k == 0 || hits[k].path != hits[k - 1].path;
    width = std::max(width, hits[k].path.size() + 1 + std::to_string(hits[k].line).size());
  }
  core::Answer answer(request.budget);
  for (const Hit& hit : hits) {
    const std::string place = std::string(hit.path) + ":" + std::to_string(hit.line);
    answer.line(place + std::string(width - place.size() + 2, ' ') + core::clip(hit.written, max_shown_line, " ..."), 1, hit.origin);
    ++out.hits;
  }
  out.text = plural(files, "file includes or imports ", "files include or import ") + request.target +
             (held ? ", resolved by path\n" : " as written; it is not in the index\n") + answer.finish("a path");
  return out;
}

}  // namespace

std::vector<std::string_view> lines_at(std::string_view bytes, const std::vector<std::uint32_t>& wanted) {
  std::vector<std::string_view> out;
  std::size_t start = 0;
  std::uint32_t number = 1;
  for (const std::uint32_t line : wanted) {
    while (number < line && start < bytes.size()) {
      const std::size_t end = bytes.find('\n', start);
      start = end == std::string_view::npos ? bytes.size() : end + 1;
      ++number;
    }
    if (number != line || start >= bytes.size()) break;
    std::size_t end = bytes.find('\n', start);
    if (end == std::string_view::npos) end = bytes.size();
    std::string_view text = bytes.substr(start, end - start);
    if (text.ends_with('\r')) text.remove_suffix(1);
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    out.push_back(text);
  }
  return out;
}

std::vector<CalleeRow> callee_rows(const store::Snapshot& snapshot, Resolver& resolver, const Definition& d, std::size_t& names) {
  const store::SegmentReader& reader = snapshot.segments()[d.file->segment];
  std::map<std::string, std::vector<store::Reference>> called;
  reader.for_each_reference([&](std::string_view callee, const store::Reference& r) {
    if (r.file != d.file->index || r.role != core::OccurrenceRole::call || r.line < d.symbol.span.first_line || r.line > d.symbol.span.last_line) return;
    called[std::string(callee)].push_back(r);
  });
  names = called.size();
  std::vector<CalleeRow> rows;
  for (const auto& [callee, uses] : called) {
    Candidates set = resolver.candidates(callee);
    std::map<std::string, std::vector<std::uint32_t>> by_place;
    for (const store::Reference& r : uses) by_place[whose(resolver, set, {d.file, r.line, r.form, r.via, true})].push_back(r.line);
    for (auto& [place, lines] : by_place) {
      std::sort(lines.begin(), lines.end());
      lines.erase(std::unique(lines.begin(), lines.end()), lines.end());
      rows.push_back({callee, place, std::move(lines)});
    }
  }
  std::stable_sort(rows.begin(), rows.end(), [](const CalleeRow& a, const CalleeRow& b) { return a.lines.front() < b.lines.front(); });
  return rows;
}

std::vector<Implementation> implementations_of(const store::Snapshot& snapshot, std::string_view target, std::string_view name,
                                               const std::vector<std::string>& paths) {
  std::vector<Implementation> hits;
  const auto live = snapshot.live_by_index();
  for (std::size_t s = 0; s < snapshot.segments().size(); ++s) {
    const store::SegmentReader& reader = snapshot.segments()[s];
    for (std::size_t i = 0; i < reader.relation_count(); ++i) {
      const store::RelationRecord r = reader.relation(i);
      if ((r.kind != core::RelationKind::base && r.kind != core::RelationKind::implements) || r.from < 0) continue;
      if (!names_target(r.target, target, name)) continue;
      const Located* file = r.file < live[s].size() ? live[s][r.file] : nullptr;
      if (file == nullptr || !passes(paths, file->record.path)) continue;
      const store::SymbolRecord symbol = reader.symbol(static_cast<std::size_t>(r.from));
      hits.push_back({core::origin(file->record.path), file->record.path, r.line, symbol.qualified, symbol.signature});
    }
  }
  std::sort(hits.begin(), hits.end(),
            [](const Implementation& a, const Implementation& b) { return std::tie(a.origin, a.path, a.line) < std::tie(b.origin, b.path, b.line); });
  return hits;
}

bool include_resolves(core::Language language, std::string_view from, core::RelationKind kind, std::string_view target, std::string_view path) {
  switch (language) {
    case core::Language::c:
    case core::Language::cpp:
      return beside(from, target, path) || anywhere(target, path);
    case core::Language::javascript:
    case core::Language::typescript:
    case core::Language::tsx:
      return script_resolves(from, target, path);
    case core::Language::python:
      return python_resolves(from, target, path);
    case core::Language::rust:
      return rust_resolves(from, kind, target, path);
    case core::Language::shell:
      return shell_resolves(from, target, path);
    default:
      return false;
  }
}

RefsOutcome refs(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const RefsRequest& request) {
  if (request.kind == RefsKind::includes) return includes(snapshot, request);
  RefsOutcome out;
  const std::string_view name = last_part(request.target);
  if (name.empty()) {
    out.error = "refs needs a name";
    return out;
  }
  if (request.kind == RefsKind::callees) return callees(snapshot, request, name);
  if (request.kind == RefsKind::implementations) return implementations(snapshot, request, name);

  // The definitions the target names. Each use is judged against them and takes the best of
  // their judgements; with none to judge against, every use of the name is a hit by name.
  Resolver resolver(snapshot);
  Candidates set = resolver.candidates(name);
  std::vector<std::size_t> targets;
  for (std::size_t i = 0; i < set.all.size(); ++i) {
    if (request.target.size() == name.size() || ends_scoped(set.all[i].qualified, request.target)) targets.push_back(i);
  }
  if (targets.empty() && request.target.size() != name.size()) {
    if (std::string miss = scoped_miss(snapshot, resolver, request.target, name); !miss.empty()) {
      out.ok = true;
      out.text = std::move(miss);
      return out;
    }
  }

  // Each live file's hit lines, by path, in three groups: resolved, through a base, and matched
  // by name only; a line once for each hit it holds.
  struct Entry {
    const Located* file = nullptr;
    std::string_view path;
    core::Origin origin = core::Origin::own;
    std::vector<std::uint32_t> lines[groups];
    std::vector<std::size_t> owners;  // beside lines[0]
    std::shared_ptr<const port::Mapped> mapped;
  };
  Judged judged = judged_uses(snapshot, resolver, set, targets, name, request.kind == RefsKind::callers, request.paths);
  const std::size_t left_out = judged.left_out;
  std::vector<Entry> entries;
  bool used[groups] = {false, false, false};
  for (auto& [path, file] : judged.files) {
    Entry entry;
    entry.file = file.file;
    entry.path = path;
    entry.origin = core::origin(path);
    for (std::size_t group = 0; group < groups; ++group) {
      used[group] = used[group] || !file.lines[group].empty();
      entry.lines[group] = std::move(file.lines[group]);
    }
    entry.owners = std::move(file.owners);
    entries.push_back(std::move(entry));
  }

  // The surest hits first, so that a cut drops those matched by name only before them, and in
  // each group the project's own code, then its tests, then vendored code. A group that is not
  // the only one is named where it starts.
  std::vector<Entry*> listed;
  for (Entry& entry : entries) listed.push_back(&entry);
  std::stable_sort(listed.begin(), listed.end(), [](const Entry* a, const Entry* b) { return a->origin < b->origin; });
  const auto places_of = [&](const Candidate& c) {
    std::string places;
    for (std::size_t i = 0; i < c.definitions.size() && i < max_places; ++i) {
      places += (i == 0 ? "" : ", ") + std::string(c.definitions[i].file->record.path) + ":" + std::to_string(c.definitions[i].symbol.span.first_line);
    }
    if (c.definitions.size() > max_places) places += ", ...";
    return places;
  };

  // The text does not choose between overloads: a target with several says its calls are theirs.
  const auto merged = [](const Candidate& c) {
    const std::size_t n = overloads(c);
    return n > 1 ? " (" + std::to_string(n) + " overloads, not told apart)" : std::string();
  };

  // The parts in order: the resolved hits, once for each target they resolve to when the target
  // names several definitions, then those through a base, then those matched by name only.
  struct Part {
    std::size_t group = 0;
    std::optional<std::size_t> owner;
    std::string title;
  };
  std::vector<Part> parts;
  if (targets.size() > 1 && used[0]) {
    for (const std::size_t t : targets) {
      const bool owns =
          std::any_of(entries.begin(), entries.end(), [&](const Entry& e) { return std::find(e.owners.begin(), e.owners.end(), t) != e.owners.end(); });
      if (owns) parts.push_back({0, t, "to " + std::string(set.all[t].qualified) + merged(set.all[t]) + "  (" + places_of(set.all[t]) + "):"});
    }
  } else {
    parts.push_back({0, std::nullopt, ""});
  }
  const bool several = used[0] + used[1] + used[2] > 1;
  parts.push_back({1, std::nullopt, several ? "through a base:" : ""});
  parts.push_back({2, std::nullopt, several ? "matched by name only:" : ""});

  const bool calls = request.kind == RefsKind::callers;
  const auto counted = [&](std::size_t n) { return plural(n, calls ? "call" : "reference", calls ? "calls" : "references"); };
  core::Answer answer(request.budget);
  std::size_t counts[groups] = {0, 0, 0};
  for (const Part& part : parts) {
    const std::size_t group = part.group;
    bool titled = part.title.empty();
    for (Entry* const listed_entry : listed) {
      Entry& entry = *listed_entry;
      const std::string_view path = entry.path;
      std::vector<std::uint32_t> hits;
      for (std::size_t k = 0; k < entry.lines[group].size(); ++k) {
        if (!part.owner || entry.owners[k] == *part.owner) hits.push_back(entry.lines[group][k]);
      }
      if (hits.empty()) continue;
      if (!entry.mapped) {
        try {
          entry.mapped = files.map(root + "/" + std::string(path));
        } catch (const std::runtime_error&) {
          continue;  // gone or unreadable since it was indexed: nothing to show
        }
      }
      if (!entry.mapped) continue;
      std::sort(hits.begin(), hits.end());
      std::vector<std::uint32_t> lines = hits;
      lines.erase(std::unique(lines.begin(), lines.end()), lines.end());
      const auto texts = lines_at(entry.mapped->bytes(), lines);
      lines.resize(texts.size());
      if (lines.empty()) continue;

      const auto& symbols = resolver.symbols(entry.file);
      std::vector<std::string> labels(lines.size());
      std::size_t label_width = 0;
      for (std::size_t k = 0; k < lines.size() && !symbols.empty(); ++k) {
        labels[k] = enclosing_label(symbols, lines[k]);
        label_width = std::max(label_width, labels[k].size());
      }
      const std::size_t width = 2 + std::to_string(lines.back()).size();
      if (!titled) answer.line(part.title, 0);
      titled = true;
      answer.line(std::string(path), 0);
      for (std::size_t k = 0; k < lines.size(); ++k) {
        const auto held = static_cast<std::size_t>(std::upper_bound(hits.begin(), hits.end(), lines[k]) - std::lower_bound(hits.begin(), hits.end(), lines[k]));
        counts[group] += held;
        const std::string number = std::to_string(lines[k]);
        std::string text = std::string(width - number.size(), ' ') + number + "  ";
        if (label_width > 0) text += labels[k] + std::string(label_width - labels[k].size() + 2, ' ');
        text += core::clip(texts[k], max_shown_line, " ...");
        if (held > 1) text += "  (" + counted(held) + ")";
        answer.line(text, held, entry.origin);
      }
    }
  }

  out.ok = true;
  out.hits = counts[0] + counts[1] + counts[2];
  const std::string none = "no " + std::string(calls ? "calls to " : "references to ");
  if (out.hits == 0 && left_out == 0) {
    out.text = none + request.target + unmatched_paths(snapshot, request.paths) + "\n";
    return out;
  }
  if (targets.empty()) {
    out.text = counted(out.hits) + " to " + subject(snapshot, request.target, name) + "\n" + answer.finish("a path");
    return out;
  }
  std::string who = request.target + ", which names " + plural(targets.size(), "definition", "definitions");
  if (targets.size() == 1) who = std::string(set.all[targets[0]].qualified) + merged(set.all[targets[0]]) + "  (" + places_of(set.all[targets[0]]) + ")";
  std::string head = counts[0] > 0 ? counted(counts[0]) + " to " + who : none + who;
  if (counts[1] > 0) head += "; " + std::to_string(counts[1]) + (counts[0] > 0 ? " more" : "") + " through a base";
  if (counts[2] > 0) head += "; " + std::to_string(counts[2]) + (counts[0] + counts[1] > 0 ? " more" : "") + " matched by name only";
  out.name_only = counts[2] > 0;
  if (left_out > 0) {
    head += "; " + left_out_text(left_out, calls, name, set.all.size() > 1);
  }
  out.text = head + "\n" + answer.finish("a path");
  return out;
}

}  // namespace argus::query

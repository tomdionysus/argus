//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/grep.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_set>

#include "argus/core/classify.h"
#include "argus/core/text.h"
#include "argus/text/match.h"
#include "argus/text/plan.h"

namespace argus::query {

namespace {

using Located = store::Snapshot::Located;
using Files = std::vector<const Located*>;  // sorted by address, so that sets combine by merging

bool searchable(const Located& file) {
  return file.record.kind == core::FileKind::text || file.record.kind == core::FileKind::structured || file.record.kind == core::FileKind::too_large;
}

Files sorted(Files files) {
  std::sort(files.begin(), files.end());
  files.erase(std::unique(files.begin(), files.end()), files.end());
  return files;
}

Files intersect(const Files& a, const Files& b) {
  Files out;
  std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
  return out;
}

Files unite(const Files& a, const Files& b) {
  Files out;
  std::set_union(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
  return out;
}

// The live files a query admits.
Files admitted(const text::TrigramQuery& query, const store::Snapshot& snapshot) {
  using Op = text::TrigramQuery::Op;
  switch (query.op) {
    case Op::none:
      return {};
    case Op::all: {
      Files out;
      for (const Located* f : snapshot.files()) {
        if (searchable(*f)) out.push_back(f);
      }
      return sorted(std::move(out));
    }
    case Op::all_of: {
      // The rarest trigrams first, so that the set shrinks at once.
      std::vector<Files> parts;
      for (const auto t : query.trigrams) parts.push_back(sorted(snapshot.holding(t)));
      std::sort(parts.begin(), parts.end(), [](const Files& a, const Files& b) { return a.size() < b.size(); });
      std::optional<Files> out;
      for (const auto& part : parts) {
        out = out ? intersect(*out, part) : part;
        if (out->empty()) return {};
      }
      for (const auto& sub : query.subs) {
        Files part = admitted(sub, snapshot);
        out = out ? intersect(*out, part) : std::move(part);
        if (out->empty()) return {};
      }
      return out.value_or(Files{});
    }
    case Op::any_of: {
      Files out;
      for (const auto t : query.trigrams) out = unite(out, sorted(snapshot.holding(t)));
      for (const auto& sub : query.subs) out = unite(out, admitted(sub, snapshot));
      return out;
    }
  }
  return {};
}

// A glob over a path: * and ? within one directory, ** across them.
bool glob(std::string_view pattern, std::string_view path) {
  if (pattern.empty()) return path.empty();
  if (pattern.starts_with("**")) {
    std::string_view rest = pattern.substr(2);
    if (rest.starts_with("/")) {
      // "**/x" matches x at any depth, the top included.
      if (glob(rest.substr(1), path)) return true;
    }
    for (std::size_t i = 0; i <= path.size(); ++i) {
      if (glob(rest, path.substr(i))) return true;
    }
    return false;
  }
  if (pattern[0] == '*') {
    for (std::size_t i = 0; i <= path.size(); ++i) {
      if (glob(pattern.substr(1), path.substr(i))) return true;
      if (i < path.size() && path[i] == '/') break;
    }
    return false;
  }
  if (path.empty()) return false;
  if (pattern[0] == '?' ? path[0] == '/' : pattern[0] != path[0]) return false;
  return glob(pattern.substr(1), path.substr(1));
}

bool admitted_by_filters(const GrepRequest& request, const Located& file) {
  const std::string_view path = file.record.path;
  if (!request.paths.empty() && std::none_of(request.paths.begin(), request.paths.end(), [&](const std::string& f) { return path_matches(f, path); })) {
    return false;
  }
  if (!request.languages.empty() && std::find(request.languages.begin(), request.languages.end(), file.record.language) == request.languages.end()) {
    return false;
  }
  return true;
}

std::string shown(std::string_view line) { return core::clip(line, max_shown_line, " ..."); }

std::vector<std::string_view> lines_of(std::string_view text) {
  std::vector<std::string_view> out;
  std::size_t start = 0;
  while (start < text.size()) {
    std::size_t end = text.find('\n', start);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = text.substr(start, end - start);
    if (line.ends_with('\r')) line.remove_suffix(1);
    out.push_back(line);
    start = end + 1;
  }
  return out;
}

std::string plural(std::size_t n, std::string_view one, std::string_view many) { return std::to_string(n) + " " + std::string(n == 1 ? one : many); }

}  // namespace

bool path_matches(std::string_view filter, std::string_view path) {
  if (filter.find_first_of("*?") != std::string_view::npos) return glob(filter, path);
  while (filter.ends_with('/')) filter.remove_suffix(1);
  if (filter.empty() || filter == ".") return true;
  return path == filter || (path.starts_with(filter) && path[filter.size()] == '/');
}

std::optional<std::string> relative_filter(std::string_view root, std::string_view cwd, std::string_view argument) {
  const std::string absolute = argument.starts_with('/') ? std::string(argument) : std::string(cwd) + "/" + std::string(argument);
  std::vector<std::string_view> parts;
  std::size_t start = 0;
  const std::string_view whole = absolute;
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
  std::string resolved;
  for (const auto part : parts) resolved += "/" + std::string(part);
  if (resolved == root) return std::string();
  if (!resolved.starts_with(root) || resolved.size() <= root.size() || resolved[root.size()] != '/') return std::nullopt;
  return resolved.substr(root.size() + 1);
}

std::string enclosing_label(const std::vector<core::Symbol>& symbols, std::uint32_t line, bool own_line) {
  std::int64_t best = -1;
  std::uint32_t narrowest = std::numeric_limits<std::uint32_t>::max();
  for (std::size_t i = 0; i < symbols.size(); ++i) {
    const core::Span span = symbols[i].span;
    // The comments just above a definition are its own, as show and brief give them.
    const std::uint32_t from = symbols[i].doc.first_line > 0 && symbols[i].doc.first_line < span.first_line ? symbols[i].doc.first_line : span.first_line;
    const bool documents = line < span.first_line && line >= from;
    if (symbols[i].kind == core::SymbolKind::namespace_ || (!documents && (span.first_line > line || (span.first_line == line && !own_line))) ||
        span.last_line < line) {
      continue;
    }
    // On a tie the later, which is the more deeply nested, wins.
    if (span.last_line - from <= narrowest) {
      narrowest = span.last_line - from;
      best = static_cast<std::int64_t>(i);
    }
  }
  if (best < 0) return {};
  std::string_view label = symbols[best].qualified;
  std::int32_t up = symbols[best].parent;
  while (up >= 0 && static_cast<std::size_t>(up) < symbols.size() && symbols[up].kind != core::SymbolKind::namespace_) up = symbols[up].parent;
  if (up >= 0 && static_cast<std::size_t>(up) < symbols.size()) {
    const std::string prefix = symbols[up].qualified + "::";
    if (label.starts_with(prefix)) label.remove_prefix(prefix.size());
  }
  constexpr std::string_view anonymous = "(anonymous)::";
  while (label.starts_with(anonymous)) label.remove_prefix(anonymous.size());
  return core::clip(label, max_label, "...");
}

namespace {

// The pattern with each `\\|` read as alternation, or nothing if it holds none. An escaped
// backslash is skipped whole, so `\\\\|` stays a backslash and an alternation.
std::optional<std::string> basic_alternation(std::string_view pattern) {
  std::string out;
  bool any = false;
  for (std::size_t i = 0; i < pattern.size(); ++i) {
    if (pattern[i] == '\\' && i + 1 < pattern.size()) {
      if (pattern[i + 1] == '|') {
        out += '|';
        any = true;
      } else {
        out += pattern.substr(i, 2);
      }
      ++i;
      continue;
    }
    out += pattern[i];
  }
  if (!any) return std::nullopt;
  return out;
}

GrepOutcome grep_as_written(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const GrepRequest& request);

}  // namespace

std::string unmatched_paths(const store::Snapshot& snapshot, const std::vector<std::string>& paths) {
  std::string out;
  if (paths.empty()) return out;
  const std::vector<const Located*> live = snapshot.files();
  for (const std::string& filter : paths) {
    if (std::any_of(live.begin(), live.end(), [&](const Located* f) { return path_matches(filter, f->record.path); })) continue;
    out += (out.empty() ? "; no file matches " : ", ") + filter;
  }
  return out;
}

GrepOutcome grep(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const GrepRequest& request) {
  GrepOutcome out = grep_as_written(files, root, snapshot, request);
  if (!out.ok || out.matches > 0 || request.literal) return out;
  const auto wider = basic_alternation(request.pattern);
  if (!wider) return out;
  GrepRequest again = request;
  again.pattern = *wider;
  GrepOutcome second = grep_as_written(files, root, snapshot, again);
  if (!second.ok || second.matches == 0) return out;
  second.fallback = true;
  second.text = "no matches for a literal |; read \\| as alternation: " + second.text;
  return second;
}

namespace {

GrepOutcome grep_as_written(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const GrepRequest& request) {
  GrepOutcome out;
  std::string error;
  const auto regex = text::parse_regex(request.pattern, {.ignore_case = request.ignore_case, .literal = request.literal}, error);
  if (!regex) {
    out.error = "cannot parse the pattern: " + error;
    return out;
  }
  auto matcher = text::Matcher::compile(*regex, error);
  if (!matcher) {
    out.error = "cannot search for the pattern: " + error;
    return out;
  }
  // The project's own files first, then its tests, then vendored code, each in path order.
  std::vector<std::pair<core::Origin, const Located*>> candidates;
  for (const Located* file : admitted(text::plan(*regex), snapshot)) candidates.emplace_back(core::origin(file->record.path), file);
  std::sort(candidates.begin(), candidates.end(),
            [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second->record.path < b.second->record.path; });

  const std::size_t before = std::min(request.before.value_or(request.context), max_context);
  const std::size_t after = std::min(request.after.value_or(request.context), max_context);
  core::Answer answer(request.budget);
  for (const auto& [origin, file] : candidates) {
    if (!admitted_by_filters(request, *file)) continue;
    std::shared_ptr<const port::Mapped> mapped;
    try {
      mapped = files.map(root + "/" + std::string(file->record.path));
    } catch (const std::runtime_error&) {
      continue;  // gone or unreadable since it was indexed: nothing to show
    }
    if (!mapped) continue;
    ++out.searched;
    std::string_view bytes = mapped->bytes();
    if (file->record.kind == core::FileKind::too_large) bytes = bytes.substr(0, std::min(bytes.size(), max_searched_bytes));
    const auto lines = lines_of(bytes);
    std::vector<std::size_t> hits;
    for (std::size_t i = 0; i < lines.size(); ++i) {
      if (matcher->matches(lines[i])) hits.push_back(i);
    }
    if (hits.empty()) continue;
    ++out.files;
    out.matches += hits.size();

    std::vector<std::string> labels(hits.size());
    std::size_t label_width = 0;
    const auto symbols = snapshot.segments()[file->segment].file_symbols(file->index);
    if (!symbols.empty()) {
      for (std::size_t k = 0; k < hits.size(); ++k) {
        labels[k] = enclosing_label(symbols, static_cast<std::uint32_t>(hits[k] + 1));
        label_width = std::max(label_width, labels[k].size());
      }
    }

    answer.line(file->record.path, 0);
    const std::size_t last_shown = std::min(lines.size() - 1, hits.back() + after);
    const std::size_t width = 2 + std::to_string(last_shown + 1).size();
    std::size_t next = 0;  // the first line not yet shown
    std::size_t h = 0;
    while (h < hits.size()) {
      const std::size_t from = hits[h] >= before ? hits[h] - before : 0;
      if (before + after > 0 && next > 0 && from > next) answer.line("  --", 0);
      // A run: the hits whose context meets, and their context.
      std::size_t to = std::min(lines.size() - 1, hits[h] + after);
      std::size_t end_hit = h + 1;
      while (end_hit < hits.size() && hits[end_hit] <= to + before + 1) {
        to = std::min(lines.size() - 1, hits[end_hit] + after);
        ++end_hit;
      }
      for (std::size_t i = std::max(from, next); i <= to; ++i) {
        const auto found = std::lower_bound(hits.begin() + h, hits.begin() + end_hit, i);
        const bool hit = found != hits.begin() + end_hit && *found == i;
        std::string number = std::to_string(i + 1);
        std::string text = std::string(width - number.size(), ' ') + number + (hit ? ": " : "- ");
        if (label_width > 0) {
          const std::string& label = hit ? labels[found - hits.begin()] : std::string();
          text += label + std::string(label_width - label.size() + 2, ' ');
        }
        text += shown(lines[i]);
        answer.line(text, hit ? 1 : 0, origin);
      }
      next = to + 1;
      h = end_hit;
    }
  }

  out.ok = true;
  if (out.matches == 0) {
    out.text = "no matches" + unmatched_paths(snapshot, request.paths) + "\n";
    return out;
  }
  out.text =
      plural(out.matches, "match", "matches") + " in " + plural(out.files, "file", "files") + "\n" + answer.finish("a path, a language or a longer pattern");
  return out;
}

}  // namespace

}  // namespace argus::query

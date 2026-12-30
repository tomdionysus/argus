//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/show.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>

#include "argus/core/text.h"
#include "argus/query/find.h"
#include "argus/query/grep.h"

namespace argus::query {
namespace {

using Located = store::Snapshot::Located;

// A source line is shown whole up to this, then cut; a minified file should not fill the budget.
constexpr std::size_t max_shown_line = 1000;

bool parse_number(std::string_view text, std::uint32_t& out) {
  if (text.empty()) return false;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
  return error == std::errc() && end == text.data() + text.size();
}

// One file's text and line starts, read once however many of its spans are shown.
class Sources {
 public:
  Sources(port::Files& files, const std::string& root) : _files(files), _root(root) {}

  struct Source {
    std::shared_ptr<const port::Mapped> mapped;
    std::vector<std::uint32_t> starts;
    std::uint32_t lines = 0;
    std::string_view text() const { return mapped->bytes(); }
  };

  // Null when the file has gone or cannot be read since it was indexed.
  const Source* get(std::string_view path) {
    const auto found = _cache.find(path);
    if (found != _cache.end()) return found->second ? &*found->second : nullptr;
    std::optional<Source> source;
    try {
      auto mapped = _files.map(_root + "/" + std::string(path));
      if (mapped) {
        source.emplace();
        source->mapped = std::move(mapped);
        source->starts = core::line_starts(source->text());
        source->lines = static_cast<std::uint32_t>(source->starts.size());
        // A final line break ends the last line rather than starting another.
        if (source->lines > 0 && source->starts.back() == source->text().size()) --source->lines;
      }
    } catch (const std::runtime_error&) {
    }
    const auto& slot = _cache.emplace(std::string(path), std::move(source)).first->second;
    return slot ? &*slot : nullptr;
  }

 private:
  port::Files& _files;
  const std::string& _root;
  std::map<std::string, std::optional<Source>, std::less<>> _cache;
};

std::size_t digits(std::uint32_t n) { return std::to_string(n).size(); }

// The heading, then each line numbered to a common width, counting what the budget leaves out.
void emit(core::Answer& answer, std::string_view path, std::uint32_t first, std::uint32_t last, std::string_view label, const Sources::Source& source) {
  std::string heading = std::string(path) + ":" + std::to_string(first);
  if (last != first) heading += "-" + std::to_string(last);
  if (!label.empty()) heading += "  " + std::string(label);
  if (!answer.line(heading, last - first + 1)) return;
  const std::size_t width = digits(last);
  for (std::uint32_t n = first; n <= last; ++n) {
    const std::string number = std::to_string(n);
    std::string line = "  " + std::string(width - number.size(), ' ') + number + "  ";
    line += core::clip(core::line_at(source.text(), source.starts, n), max_shown_line, " ...");
    if (!answer.line(line)) {
      answer.omit(last - n);
      return;
    }
  }
}

constexpr std::string_view kNarrow = "a line span (path:first-last)";

ShowOutcome show_span(Sources& sources, const store::Snapshot& snapshot, const LineSpan& span, std::size_t budget) {
  ShowOutcome out;
  const Located* file = snapshot.find(span.path);
  if (file == nullptr) {
    out.error = "the index holds no file " + span.path + ": it is missing, outside the file set, or excluded";
    return out;
  }
  if (file->record.kind == core::FileKind::binary) {
    out.error = span.path + " is binary";
    return out;
  }
  const Sources::Source* source = sources.get(span.path);
  if (source == nullptr) {
    out.error = span.path + " cannot be read";
    return out;
  }
  if (span.first == 0 || span.last < span.first) {
    out.error = "a line span is first-last, counted from 1, with last no less than first";
    return out;
  }
  if (span.first > source->lines) {
    out.error = span.path + " has " + std::to_string(source->lines) + " lines";
    return out;
  }
  const std::uint32_t last = std::min(span.last, source->lines);
  // The innermost definition holding the whole span names it.
  std::string label;
  std::uint32_t narrowest = std::numeric_limits<std::uint32_t>::max();
  for (const auto& symbol : snapshot.segments()[file->segment].file_symbols(file->index)) {
    if (symbol.span.first_line <= span.first && symbol.span.last_line >= last && symbol.span.last_line - symbol.span.first_line < narrowest) {
      narrowest = symbol.span.last_line - symbol.span.first_line;
      label = "in " + symbol.qualified;
    }
  }
  core::Answer answer(budget);
  emit(answer, span.path, span.first, last, label, *source);
  out.ok = true;
  out.shown = 1;
  out.text = answer.finish(kNarrow);
  return out;
}

ShowOutcome show_name(Sources& sources, const store::Snapshot& snapshot, const ShowRequest& request) {
  ShowOutcome out;
  out.ok = true;
  struct Shown {
    Definition definition;
    const Sources::Source* source = nullptr;
    std::uint32_t first = 0;
    bool body = false;
  };
  std::vector<Shown> shown;
  for (const Definition& d : definitions_named(snapshot, request.target)) {
    const std::string_view path = d.file->record.path;
    if (!request.paths.empty() &&
        std::none_of(request.paths.begin(), request.paths.end(), [&](const std::string& filter) { return path_matches(filter, path); })) {
      continue;
    }
    const Sources::Source* source = sources.get(path);
    if (source == nullptr || d.symbol.span.first_line == 0 || d.symbol.span.last_line > source->lines) continue;
    Shown s{d, source, d.symbol.span.first_line};
    if (d.symbol.doc.first_line != 0 && d.symbol.doc.first_line < s.first) s.first = d.symbol.doc.first_line;
    // A definition with a body is what is usually wanted; a lone declaration line without a brace
    // is shown after it.
    s.body = d.symbol.span.last_line > d.symbol.span.first_line ||
             core::line_at(source->text(), source->starts, d.symbol.span.first_line).find('{') != std::string_view::npos;
    shown.push_back(s);
  }
  if (shown.empty()) {
    out.text = "no definition named " + request.target + "; find gives close matches\n";
    return out;
  }
  std::sort(shown.begin(), shown.end(), [](const Shown& a, const Shown& b) {
    if (a.body != b.body) return a.body;
    if (a.definition.file->record.path != b.definition.file->record.path) return a.definition.file->record.path < b.definition.file->record.path;
    return a.first < b.first;
  });
  core::Answer answer(request.budget);
  for (const Shown& s : shown) {
    const std::uint32_t last = s.definition.symbol.span.last_line;
    if (answer.full()) {
      answer.omit(last - s.first + 1);
      continue;
    }
    emit(answer, s.definition.file->record.path, s.first, last, s.definition.symbol.qualified, *s.source);
    ++out.shown;
  }
  out.text = answer.finish(kNarrow);
  return out;
}

}  // namespace

std::optional<LineSpan> parse_span(std::string_view target) {
  const std::size_t colon = target.rfind(':');
  if (colon == std::string_view::npos || colon == 0 || target[colon - 1] == ':') return std::nullopt;
  const std::string_view lines = target.substr(colon + 1);
  const std::size_t dash = lines.find('-');
  LineSpan span{std::string(target.substr(0, colon))};
  if (!parse_number(lines.substr(0, dash), span.first)) return std::nullopt;
  span.last = span.first;
  if (dash != std::string_view::npos && !parse_number(lines.substr(dash + 1), span.last)) return std::nullopt;
  return span;
}

ShowOutcome show(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const ShowRequest& request) {
  const std::string_view target = core::trim(request.target);
  if (target.empty()) {
    ShowOutcome out;
    out.error = "show needs a name or a line span (path:first-last)";
    return out;
  }
  Sources sources(files, root);
  if (const auto span = parse_span(target)) return show_span(sources, snapshot, *span, request.budget);
  ShowRequest named = request;
  named.target = std::string(target);
  return show_name(sources, snapshot, named);
}

}  // namespace argus::query

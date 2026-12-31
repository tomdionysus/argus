//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/resolve.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <set>

#include "argus/core/classify.h"
#include "argus/lang/types.h"
#include "argus/query/grep.h"
#include "argus/query/refs.h"

namespace argus::query {

namespace {

using Located = store::Snapshot::Located;
using core::OccurrenceForm;
using core::SymbolKind;

constexpr std::size_t max_depth = 8;     // bases followed above a type
constexpr std::size_t max_steps = 16;    // segments of a receiver chain followed
constexpr std::size_t max_walks = 64;    // files whose includers one query works out
constexpr std::size_t max_judged = 128;  // definitions a use is judged against; past it, by name
constexpr std::size_t max_members = 24;  // members a scoped miss names

bool c_family(core::Language language) { return language == core::Language::c || language == core::Language::cpp; }

bool script(core::Language language) {
  return language == core::Language::javascript || language == core::Language::typescript || language == core::Language::tsx;
}

// A kind whose definitions hold members.
bool holds_members(SymbolKind kind) {
  return kind == SymbolKind::class_ || kind == SymbolKind::struct_ || kind == SymbolKind::union_ || kind == SymbolKind::interface ||
         kind == SymbolKind::trait || kind == SymbolKind::impl;
}

bool is_alias(SymbolKind kind) { return kind == SymbolKind::alias || kind == SymbolKind::type; }

std::string_view trimmed(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == ';')) text.remove_suffix(1);
  return text;
}

// A name as written, less a leading `::` and its template arguments.
std::string_view plain(std::string_view written) {
  written = trimmed(written);
  if (written.starts_with("::")) written.remove_prefix(2);
  return trimmed(written.substr(0, written.find('<')));
}

std::string scope_of(std::string_view qualified, std::string_view name) {
  if (!qualified.ends_with(name)) return {};
  qualified.remove_suffix(name.size());
  if (qualified.ends_with("::")) {
    qualified.remove_suffix(2);
  } else if (qualified.ends_with(".")) {
    qualified.remove_suffix(1);
  }
  return clean(qualified);
}

// Whether what is written in `inner` sees the names of `scope` without a qualifier.
bool encloses(std::string_view scope, std::string_view inner) {
  if (scope.empty() || inner == scope) return true;
  if (inner.size() <= scope.size() || !inner.starts_with(scope)) return false;
  const std::string_view rest = inner.substr(scope.size());
  return rest.starts_with("::") || rest.starts_with(".");
}

// Two spellings that may be one name: one ends the other.
bool compatible(std::string_view a, std::string_view b) { return ends_scoped(a, b) || ends_scoped(b, a); }

// A type no index defines: the languages' own and their standard libraries' commonest.
bool builtin(std::string_view type) {
  static constexpr std::string_view kNames[] = {
      "int", "char", "bool",   "float", "double", "long",  "short", "unsigned", "signed",   "void",     "size_t",   "string",  "String",
      "str", "Vec",  "Option", "Box",   "number", "Array", "Map",   "Set",      "Promise",  "list",     "dict",     "tuple",   "bytes",
      "i32", "u32",  "i64",    "u64",   "usize",  "u8",    "f64",   "uint8_t",  "uint16_t", "uint32_t", "uint64_t", "int32_t", "int64_t",
  };
  return type == "std" || type.starts_with("std::") || std::find(std::begin(kNames), std::end(kNames), type) != std::end(kNames);
}

std::string_view directory_of(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? std::string_view() : path.substr(0, slash);
}

std::string_view base_name(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

// The words of an include or import target that a file it names could be known by.
std::vector<std::string_view> words_of(core::Language language, std::string_view target) {
  std::vector<std::string_view> out;
  if (language == core::Language::rust) {
    for (std::size_t start = 0; start <= target.size();) {
      std::size_t end = target.find("::", start);
      if (end == std::string_view::npos) end = target.size();
      if (end > start) out.push_back(target.substr(start, end - start));
      start = end + 2;
    }
    return out;
  }
  if (language == core::Language::python) {
    while (target.ends_with('.')) target.remove_suffix(1);
    const std::size_t dot = target.rfind('.');
    const std::string_view last = dot == std::string_view::npos ? target : target.substr(dot + 1);
    if (!last.empty()) out.push_back(last);
    return out;
  }
  const std::string_view last = base_name(target);
  if (last.empty()) return out;
  out.push_back(last);
  if (const std::size_t dot = last.find('.'); dot != std::string_view::npos && dot > 0) out.push_back(last.substr(0, dot));
  if (const std::size_t dot = last.rfind('.'); dot != std::string_view::npos && dot > 0 && dot != last.find('.')) out.push_back(last.substr(0, dot));
  return out;
}

}  // namespace

bool one_family(core::Language a, core::Language b) { return a == b || (c_family(a) && c_family(b)) || (script(a) && script(b)); }

std::string clean(std::string_view scope) {
  std::string out(scope);
  for (const std::string_view part : {"(anonymous)::", "::(anonymous)", "(anonymous)"}) {
    for (std::size_t at = out.find(part); at != std::string::npos; at = out.find(part)) out.erase(at, part.size());
  }
  return out;
}

bool ends_scoped(std::string_view a, std::string_view b) {
  if (a == b) return true;
  if (a.size() <= b.size() || !a.ends_with(b)) return false;
  const std::string_view before = a.substr(0, a.size() - b.size());
  return before.ends_with("::") || before.ends_with(".");
}

namespace {

bool name_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$'; }

// One parameter's type: its default and its name dropped, its spaces gone. `name: type` (as
// TypeScript and Python write it) is its type; an untyped name is any type.
std::string parameter_type(std::string_view p, bool typed) {
  int depth = 0;
  std::size_t colon = std::string_view::npos;
  for (std::size_t i = 0; i < p.size(); ++i) {
    const char c = p[i];
    if (c == '(' || c == '<' || c == '[' || c == '{') ++depth;
    if (c == ')' || c == '>' || c == ']' || c == '}') --depth;
    if (depth == 0 && c == '=' && (i + 1 >= p.size() || p[i + 1] != '=') &&
        (i == 0 || (p[i - 1] != '=' && p[i - 1] != '!' && p[i - 1] != '<' && p[i - 1] != '>'))) {
      p = p.substr(0, i);
      break;
    }
    if (depth == 0 && c == ':' && colon == std::string_view::npos && (i + 1 >= p.size() || p[i + 1] != ':') && (i == 0 || p[i - 1] != ':')) colon = i;
  }
  const auto trim = [](std::string_view v) {
    while (!v.empty() && std::isspace(static_cast<unsigned char>(v.front()))) v.remove_prefix(1);
    while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.remove_suffix(1);
    return v;
  };
  if (colon != std::string_view::npos && colon < p.size()) {
    p = trim(p.substr(colon + 1));
  } else {
    p = trim(p);
    std::size_t end = p.size();
    while (end > 0 && name_char(p[end - 1])) --end;
    const std::string_view head = trim(p.substr(0, end));
    if (end < p.size() && !head.empty() && !head.ends_with("::")) {
      std::size_t start = head.size();
      while (start > 0 && name_char(head[start - 1])) --start;
      static constexpr std::string_view words[] = {"const", "volatile", "unsigned", "signed", "struct", "class", "enum",
                                                   "union", "typename", "mut",      "ref",    "in",     "out"};
      const std::string_view last = head.substr(start);
      if (!last.empty() || head.back() == '*' || head.back() == '&' || head.back() == '>' || head.back() == ']' || head.back() == ')') {
        if (std::find(std::begin(words), std::end(words), last) == std::end(words) || last.empty()) p = head;
      }
    } else if (!typed && end == 0 && !p.empty() && name_char(p.front())) {
      return "?";  // a bare name: untyped, as JavaScript or Python write it
    }
  }
  std::string out;
  for (const char c : p) {
    if (!std::isspace(static_cast<unsigned char>(c))) out += c;
  }
  return out;
}

// The parameter types of a signature's first parameter list after `name`, or nullopt with none.
std::optional<std::vector<std::string>> parameter_types(std::string_view signature, std::string_view name, bool typed) {
  std::size_t at = 0;
  while (true) {
    at = signature.find(name, at);
    if (at == std::string_view::npos) return std::nullopt;
    const bool starts = at == 0 || !name_char(signature[at - 1]);
    std::size_t after = at + name.size();
    while (after < signature.size() && std::isspace(static_cast<unsigned char>(signature[after]))) ++after;
    if (starts && after < signature.size() && (signature[after] == '(' || signature[after] == '<')) {
      at = after;
      break;
    }
    at += name.size();
  }
  if (signature[at] == '<') {  // a template's or generic's parameters first
    int depth = 0;
    for (; at < signature.size(); ++at) {
      if (signature[at] == '<') ++depth;
      if (signature[at] == '>' && --depth == 0) break;
    }
    at = signature.find('(', at);
    if (at == std::string_view::npos) return std::nullopt;
  }
  std::vector<std::string> types;
  int depth = 0;
  std::size_t from = at + 1;
  for (std::size_t i = at; i < signature.size(); ++i) {
    const char c = signature[i];
    if (c == '(' || c == '<' || c == '[' || c == '{') ++depth;
    if (c == ')' || c == '>' || c == ']' || c == '}') --depth;
    if ((depth == 1 && c == ',') || (depth == 0 && c == ')')) {
      std::string type = parameter_type(signature.substr(from, i - from), typed);
      if (!type.empty() && type != "void") types.push_back(std::move(type));
      from = i + 1;
    }
    if (depth == 0) return types;
  }
  return types;  // cut short: what it holds
}

}  // namespace

std::size_t overloads(const Candidate& candidate) {
  std::set<std::vector<std::string>> seen;
  for (const Definition& d : candidate.definitions) {
    const core::SymbolKind kind = d.symbol.kind;
    if (kind != core::SymbolKind::function && kind != core::SymbolKind::method) continue;
    // A lone word is a type where types come before names, and a name elsewhere.
    const bool typed = d.file->record.language == core::Language::c || d.file->record.language == core::Language::cpp;
    if (auto types = parameter_types(d.symbol.signature, d.symbol.name, typed)) seen.insert(std::move(*types));
  }
  return seen.size();
}

std::vector<const Definition*> overload_places(const Candidate& candidate, const store::Snapshot::Located* first) {
  const auto header = [](std::string_view path) {
    const std::size_t dot = path.rfind('.');
    const std::string_view ext = dot == std::string_view::npos ? std::string_view() : path.substr(dot);
    return ext == ".h" || ext == ".hh" || ext == ".hpp" || ext == ".hxx" || ext == ".inl";
  };
  std::vector<const Definition*> order;
  for (const Definition& d : candidate.definitions) order.push_back(&d);
  std::stable_sort(order.begin(), order.end(), [&](const Definition* a, const Definition* b) {
    const auto rank = [&](const Definition* d) { return d->file == first ? 0 : header(d->file->record.path) ? 2 : 1; };
    return rank(a) < rank(b);
  });
  std::set<std::vector<std::string>> seen;
  std::vector<const Definition*> out;
  for (const Definition* d : order) {
    const core::SymbolKind kind = d->symbol.kind;
    if (kind != core::SymbolKind::function && kind != core::SymbolKind::method) continue;
    const bool typed = d->file->record.language == core::Language::c || d->file->record.language == core::Language::cpp;
    auto types = parameter_types(d->symbol.signature, d->symbol.name, typed);
    if (types && seen.insert(std::move(*types)).second) out.push_back(d);
  }
  return out;
}

std::vector<Definition> definitions_of(const store::Snapshot& snapshot, std::string_view name, std::string_view target) {
  std::vector<Definition> out;
  const bool scoped = target != name;
  for (std::size_t s = 0; s < snapshot.segments().size(); ++s) {
    const store::SegmentReader& reader = snapshot.segments()[s];
    for (const std::uint32_t index : reader.named(name, false)) {
      const store::SymbolRecord symbol = reader.symbol(index);
      if (symbol.name != name) continue;
      if (scoped && !ends_scoped(symbol.qualified, target)) continue;
      const Located* file = snapshot.find(reader.file(symbol.file).path);
      if (file == nullptr || file->segment != s || file->index != symbol.file) continue;
      out.push_back({file, symbol});
    }
  }
  std::sort(out.begin(), out.end(), [](const Definition& a, const Definition& b) {
    return a.file->record.path != b.file->record.path ? a.file->record.path < b.file->record.path : a.symbol.span.first_line < b.symbol.span.first_line;
  });
  return out;
}

const std::vector<Definition>& Resolver::named(std::string_view name) {
  if (const auto it = _named.find(name); it != _named.end()) return it->second;
  return _named.emplace(std::string(name), definitions_of(_snapshot, name, name)).first->second;
}

const std::vector<core::Symbol>& Resolver::symbols(const Located* file) {
  if (const auto it = _symbols.find(file); it != _symbols.end()) return it->second;
  return _symbols.emplace(file, _snapshot.segments()[file->segment].file_symbols(file->index)).first->second;
}

bool Resolver::is_type(std::string_view qualified) {
  if (qualified.empty()) return false;
  if (const auto it = _types.find(qualified); it != _types.end()) return it->second;
  bool found = false;
  for (const Definition& d : named(last_part(qualified))) {
    if (holds_members(d.symbol.kind) && clean(d.symbol.qualified) == qualified) {
      found = true;
      break;
    }
  }
  return _types.emplace(std::string(qualified), found).first->second;
}

// A top-level declaration of a JavaScript or TypeScript module that it does not export: no other
// file can name it. A file is a module when it exports something. A declaration is exported where
// it is made, or by a statement of its own (`export default Scene`, `export { a, b }`).
bool Resolver::module_own(const Definition& d) {
  const core::Language language = d.file->record.language;
  if (language != core::Language::javascript && language != core::Language::typescript && language != core::Language::tsx) return false;
  if (d.symbol.parent >= 0) return false;
  const std::string_view signature = d.symbol.signature;
  if (signature.starts_with("export ") || signature.starts_with("declare ")) return false;
  const auto [it, added] = _modules.emplace(d.file, Module{});
  Module& module = it->second;
  if (added) {
    for (const core::Relation& r : _snapshot.segments()[d.file->segment].file_relations(d.file->index)) {
      if (r.kind == core::RelationKind::exports) module.named.push_back(r.target);
    }
    module.exports = !module.named.empty();
    for (const core::Symbol& s : symbols(d.file)) {
      if (module.exports) break;
      module.exports = s.parent < 0 && s.signature.starts_with("export ");
    }
  }
  if (!module.exports) return false;
  return std::find(module.named.begin(), module.named.end(), d.symbol.name) == module.named.end();
}

Candidates Resolver::candidates(std::string_view name) {
  Candidates set;
  // A shell function has no scope but its file, and what an anonymous namespace holds is its
  // file's own: two scripts' `log`s, or two sources' `(anonymous)::hex`, are two candidates.
  std::map<std::pair<std::string_view, std::string_view>, std::size_t> at;
  for (const Definition& d : named(name)) {
    const core::Language language = d.file->record.language;
    const bool anonymous = c_family(language) && d.symbol.qualified.find("(anonymous)") != std::string_view::npos;
    const bool unexported = module_own(d);
    const bool own_file = language == core::Language::shell || anonymous || unexported;
    const std::string_view file = own_file ? std::string_view(d.file->record.path) : std::string_view();
    const auto [it, added] = at.emplace(std::pair{std::string_view(d.symbol.qualified), file}, set.all.size());
    if (added) {
      Candidate c;
      c.qualified = d.symbol.qualified;
      c.scope = scope_of(d.symbol.qualified, name);
      set.all.push_back(std::move(c));
    }
    Candidate& c = set.all[it->second];
    c.definitions.push_back(d);
    if (unexported) c.own = d.file;
    if (c.member) continue;
    if (d.symbol.kind == SymbolKind::method || d.symbol.kind == SymbolKind::field) {
      c.member = true;
    } else if (d.symbol.parent >= 0) {
      const store::SymbolRecord parent = _snapshot.segments()[d.file->segment].symbol(static_cast<std::size_t>(d.symbol.parent));
      // The values of a plain C enum are names of the scope around it; a scoped one's are not.
      const bool scoped_enum =
          parent.kind == SymbolKind::enum_ && (!c_family(d.file->record.language) || parent.signature.find("enum class") != std::string_view::npos ||
                                               parent.signature.find("enum struct") != std::string_view::npos);
      c.member = holds_members(parent.kind) || scoped_enum;
    }
    if (!c.member) c.member = is_type(c.scope);
  }
  return set;
}

const std::vector<std::string>& Resolver::ancestors(std::string_view type) {
  if (const auto it = _ancestors.find(type); it != _ancestors.end()) return it->second;
  if (!_bases) {
    _bases.emplace();
    const auto live = _snapshot.live_by_index();
    for (std::size_t s = 0; s < _snapshot.segments().size(); ++s) {
      const store::SegmentReader& reader = _snapshot.segments()[s];
      for (std::size_t i = 0; i < reader.relation_count(); ++i) {
        const store::RelationRecord r = reader.relation(i);
        if ((r.kind != core::RelationKind::base && r.kind != core::RelationKind::implements) || r.from < 0) continue;
        if (r.file >= live[s].size() || live[s][r.file] == nullptr) continue;
        std::string from = clean(reader.symbol(static_cast<std::size_t>(r.from)).qualified);
        const std::string_view base = plain(r.target);
        if (from.empty() || base.empty()) continue;
        std::string key(last_part(from));
        (*_bases)[std::move(key)].push_back({std::move(from), std::string(base)});
      }
    }
  }
  std::vector<std::string> out;
  std::vector<std::string> frontier{std::string(type)};
  for (std::size_t depth = 0; depth < max_depth && !frontier.empty(); ++depth) {
    std::vector<std::string> next;
    for (const std::string& derived : frontier) {
      const auto it = _bases->find(std::string(last_part(derived)));
      if (it == _bases->end()) continue;
      for (const Edge& e : it->second) {
        if (!compatible(e.from, derived) || std::find(out.begin(), out.end(), e.base) != out.end()) continue;
        out.push_back(e.base);
        next.push_back(e.base);
      }
    }
    frontier = std::move(next);
  }
  return _ancestors.emplace(std::string(type), std::move(out)).first->second;
}

bool Resolver::derives(std::string_view derived, std::string_view base) {
  if (derived.empty() || base.empty()) return false;
  const auto& above = ancestors(derived);
  return std::any_of(above.begin(), above.end(), [&](const std::string& a) { return compatible(a, base); });
}

Resolver::Place Resolver::place(const Use& use) {
  const auto& all = symbols(use.file);
  std::int64_t best = -1;
  std::uint32_t narrowest = 0;
  for (std::size_t i = 0; i < all.size(); ++i) {
    const core::Span span = all[i].span;
    if (span.first_line > use.line || span.last_line < use.line) continue;
    // On a tie the later, which is the more deeply nested, wins.
    if (best < 0 || span.last_line - span.first_line <= narrowest) {
      narrowest = span.last_line - span.first_line;
      best = static_cast<std::int64_t>(i);
    }
  }
  Place at;
  at.file = use.file;
  if (best < 0) return at;
  const core::Symbol& inner = all[static_cast<std::size_t>(best)];
  const bool is_scope =
      holds_members(inner.kind) || inner.kind == SymbolKind::enum_ || inner.kind == SymbolKind::namespace_ || inner.kind == SymbolKind::module;
  at.in = is_scope ? clean(inner.qualified) : scope_of(inner.qualified, inner.name);
  for (std::int64_t up = best; up >= 0 && static_cast<std::size_t>(up) < all.size(); up = all[static_cast<std::size_t>(up)].parent) {
    if (holds_members(all[static_cast<std::size_t>(up)].kind)) {
      at.type = clean(all[static_cast<std::size_t>(up)].qualified);
      return at;
    }
  }
  if (is_type(at.in)) at.type = at.in;  // a method defined outside its class
  return at;
}

const std::vector<std::size_t>& Resolver::ending(Candidates& set, std::string_view tail) {
  if (const auto it = set.ending.find(tail); it != set.ending.end()) return it->second;
  std::vector<std::size_t> out;
  for (std::size_t i = 0; i < set.all.size(); ++i) {
    if (ends_scoped(set.all[i].scope, tail)) out.push_back(i);
  }
  return set.ending.emplace(std::string(tail), std::move(out)).first->second;
}

void Resolver::build_graph() {
  _graph.emplace();
  const auto files = _snapshot.files();
  _graph->included_by.resize(files.size());
  std::unordered_map<std::string_view, std::vector<std::uint32_t>> known_by;
  for (std::uint32_t id = 0; id < files.size(); ++id) {
    _graph->ids.emplace(files[id], id);
    const std::string_view path = files[id]->record.path;
    const std::string_view base = base_name(path);
    known_by[base].push_back(id);
    const std::string_view stem = base.substr(0, base.find('.'));
    if (stem.empty() || stem == base) continue;
    known_by[stem].push_back(id);
    if (const std::size_t dot = base.rfind('.'); dot != base.find('.')) known_by[base.substr(0, dot)].push_back(id);
    if (stem == "index" || stem == "__init__" || stem == "mod") {
      if (const std::string_view directory = base_name(directory_of(path)); !directory.empty()) known_by[directory].push_back(id);
    }
  }
  const auto live = _snapshot.live_by_index();
  std::vector<std::uint32_t> found;
  for (std::size_t s = 0; s < _snapshot.segments().size(); ++s) {
    const store::SegmentReader& reader = _snapshot.segments()[s];
    for (std::size_t i = 0; i < reader.relation_count(); ++i) {
      const store::RelationRecord r = reader.relation(i);
      if (r.kind != core::RelationKind::include && r.kind != core::RelationKind::import) continue;
      const Located* file = r.file < live[s].size() ? live[s][r.file] : nullptr;
      if (file == nullptr) continue;
      const std::uint32_t from = _graph->ids.at(file);
      const core::Language language = file->record.language;
      found.clear();
      for (const std::string_view word : words_of(language, r.target)) {
        const auto it = known_by.find(word);
        if (it == known_by.end()) continue;
        for (const std::uint32_t id : it->second) {
          if (id != from && include_resolves(language, file->record.path, r.kind, r.target, files[id]->record.path)) found.push_back(id);
        }
      }
      std::sort(found.begin(), found.end());
      found.erase(std::unique(found.begin(), found.end()), found.end());
      if (c_family(language) && found.size() > 1) {
        // A path names several files only as a suffix: the one beside the includer, then the one
        // at that path from the root, is what a build would take.
        const std::string_view directory = directory_of(file->record.path);
        const std::string here = directory.empty() ? std::string(r.target) : std::string(directory) + "/" + std::string(r.target);
        for (const std::string_view exact : {std::string_view(here), r.target}) {
          const auto it = std::find_if(found.begin(), found.end(), [&](std::uint32_t id) { return files[id]->record.path == exact; });
          if (it != found.end()) {
            found.assign(1, *it);
            break;
          }
        }
      }
      for (const std::uint32_t id : found) _graph->included_by[id].push_back(from);
    }
  }
}

std::optional<bool> Resolver::reaches(const Located* from, const Located* to) {
  if (from == to) return true;
  if (!_graph) build_graph();
  const auto source = _graph->ids.find(from);
  const auto target = _graph->ids.find(to);
  if (source == _graph->ids.end() || target == _graph->ids.end()) return std::nullopt;
  auto it = _reaching.find(target->second);
  if (it == _reaching.end()) {
    if (_reaching.size() >= max_walks) return std::nullopt;
    std::vector<bool> reaching(_graph->included_by.size(), false);
    std::vector<std::uint32_t> pending{target->second};
    while (!pending.empty()) {
      const std::uint32_t at = pending.back();
      pending.pop_back();
      for (const std::uint32_t includer : _graph->included_by[at]) {
        if (reaching[includer]) continue;
        reaching[includer] = true;
        pending.push_back(includer);
      }
    }
    it = _reaching.emplace(target->second, std::move(reaching)).first;
  }
  return it->second[source->second];
}

// Whether the use's file is, or reaches, a file defining the candidate; nothing when the graph was
// asked more than it keeps.
std::optional<bool> Resolver::reaches_any(const Use& use, Candidates& set, std::size_t which) {
  if (set.unreached) return std::nullopt;
  for (const Definition& d : set.all[which].definitions) {
    const auto reached = reaches(use.file, d.file);
    if (!reached) {
      set.unreached = true;
      return std::nullopt;
    }
    if (*reached) return true;
  }
  return false;
}

// Two definitions the text fits equally: the one whose files the use's file reaches.
Sure Resolver::by_reach(const Use& use, Candidates& set, std::size_t which, const std::vector<std::size_t>& rivals) {
  const auto mine = reaches_any(use, set, which);
  if (!mine) return Sure::by_name;
  bool theirs = false;
  for (const std::size_t rival : rivals) {
    const auto reached = reaches_any(use, set, rival);
    if (!reached) return Sure::by_name;
    theirs = theirs || *reached;
  }
  if (*mine && !theirs) return Sure::resolved;
  if (!*mine && theirs) return Sure::ruled_out;
  return Sure::by_name;
}

// A use through `type`, which derives from the candidate's: the member is the candidate's unless
// the type, or a base of it nearer than the candidate's, declares its own.
Sure Resolver::inherited(std::string_view type, Candidates& set, std::size_t which) {
  const Candidate& c = set.all[which];
  for (std::size_t i = 0; i < set.all.size(); ++i) {
    if (i == which || !set.all[i].member) continue;
    const std::string_view nearer = set.all[i].scope;
    if (ends_scoped(nearer, type)) return Sure::ruled_out;
    if (!derives(type, nearer) || derives(c.scope, nearer)) continue;
    // Declared between the two it hides the candidate's; on another branch, either may be meant.
    return derives(nearer, c.scope) ? Sure::ruled_out : Sure::by_name;
  }
  return Sure::resolved;
}

// A use reached through an object of type `type`, as written.
Sure Resolver::through(std::string_view type, const Use& use, Candidates& set, std::size_t which, bool followed) {
  type = plain(type);
  if (type.empty()) return Sure::by_name;
  const Candidate& c = set.all[which];
  if (ends_scoped(c.scope, type)) {
    std::vector<std::size_t> rivals;
    for (const std::size_t i : ending(set, type)) {
      if (i != which && set.all[i].member) rivals.push_back(i);
    }
    return rivals.empty() ? Sure::resolved : by_reach(use, set, which, rivals);
  }
  if (derives(type, c.scope)) return inherited(type, set, which);
  if (derives(c.scope, type)) return Sure::related;
  if (builtin(type)) return Sure::ruled_out;
  bool defined = false;
  for (const Definition& d : named(last_part(type))) {
    if (!ends_scoped(clean(d.symbol.qualified), type)) continue;
    if (is_alias(d.symbol.kind)) {
      // `using X = Y`: the type it names, followed once. A typedef says too little here.
      const std::size_t equals = d.symbol.signature.find('=');
      if (followed || equals == std::string_view::npos) return Sure::by_name;
      const std::string aliased = lang::reached_type(d.file->record.language, trimmed(d.symbol.signature.substr(equals + 1)), false);
      return aliased.empty() ? Sure::by_name : through(aliased, use, set, which, true);
    }
    defined = defined || holds_members(d.symbol.kind) || d.symbol.kind == SymbolKind::enum_;
  }
  return defined ? Sure::ruled_out : Sure::by_name;
}

// A use written `qualifier::name`.
Sure Resolver::scoped(std::string_view qualifier, const Use& use, Candidates& set, std::size_t which) {
  // `::name`: the definition in no scope, and no member.
  if (qualifier == "::") return !set.all[which].member && set.all[which].scope.empty() ? Sure::resolved : Sure::ruled_out;
  qualifier = plain(qualifier);
  if (qualifier.empty()) return Sure::by_name;
  const Candidate& c = set.all[which];
  if (qualifier == "Self") {
    const Place at = place(use);
    return at.type.empty() ? Sure::by_name : through(at.type, use, set, which, false);
  }
  const auto& fitting = ending(set, qualifier);
  if (ends_scoped(c.scope, qualifier)) {
    std::vector<std::size_t> rivals;
    for (const std::size_t i : fitting) {
      if (i != which) rivals.push_back(i);
    }
    return rivals.empty() ? Sure::resolved : by_reach(use, set, which, rivals);
  }
  if (c.member && derives(qualifier, c.scope)) return inherited(qualifier, set, which);
  if (!fitting.empty() || builtin(qualifier)) return Sure::ruled_out;
  for (const Definition& d : named(last_part(qualifier))) {
    if (!ends_scoped(clean(d.symbol.qualified), qualifier)) continue;
    if (is_alias(d.symbol.kind)) return Sure::by_name;
    if (holds_members(d.symbol.kind) || d.symbol.kind == SymbolKind::enum_ || d.symbol.kind == SymbolKind::namespace_ || d.symbol.kind == SymbolKind::module) {
      return Sure::ruled_out;
    }
  }
  return Sure::by_name;
}

// A use written as the name alone, and no local.
Sure Resolver::bare(const Use& use, Candidates& set, std::size_t which) {
  const Candidate& c = set.all[which];
  const Place at = place(use);
  if (c.member) {
    if (at.type.empty()) return Sure::ruled_out;
    if (at.type == c.scope || encloses(c.scope, at.type)) return Sure::resolved;
    if (derives(at.type, c.scope)) return inherited(at.type, set, which);
    return derives(c.scope, at.type) ? Sure::related : Sure::ruled_out;
  }
  if (!at.type.empty()) {
    // The type the use is in has, or inherits, a member of the name, which hides the rest.
    const auto hidden_by = [&](std::string_view type) {
      const auto& fitting = ending(set, type);
      return std::any_of(fitting.begin(), fitting.end(), [&](std::size_t i) { return set.all[i].member; });
    };
    if (hidden_by(at.type)) return Sure::ruled_out;
    for (const std::string& above : ancestors(at.type)) {
      if (hidden_by(above)) return Sure::ruled_out;
    }
  }
  // Of the definitions the file reaches, the one in the nearest scope around the use is meant.
  bool reached_mine = false;
  bool reached_other = false;
  std::optional<std::size_t> nearest;
  for (std::size_t i = 0; i < set.all.size(); ++i) {
    if (set.all[i].member) continue;
    const auto reached = reaches_any(use, set, i);
    if (!reached) return Sure::by_name;
    if (!*reached) continue;
    (i == which ? reached_mine : reached_other) = true;
    if (encloses(set.all[i].scope, at.in) && (!nearest || set.all[i].scope.size() > set.all[*nearest].scope.size())) nearest = i;
  }
  if (nearest) return *nearest == which ? Sure::resolved : Sure::by_name;
  if (reached_mine) return reached_other ? Sure::by_name : Sure::resolved;
  return reached_other ? Sure::ruled_out : Sure::by_name;
}

// The type an access through `receiver` reaches, a receiver that is no local: a field of the type
// the use is in, a variable, or a field every type declares alike. Empty when the index does not
// say.
std::string Resolver::receiver_type(std::string_view receiver, std::optional<bool> arrow, const Place& at, core::Language language) {
  const bool dotted = receiver.starts_with('.');
  if (dotted) receiver.remove_prefix(1);
  std::vector<Definition> found;
  for (const Definition& d : named(receiver)) {
    if (one_family(d.file->record.language, language)) found.push_back(d);
  }
  const auto reached = [&](const Definition& d) {
    const core::Language written = d.file->record.language;
    std::string declared = lang::declared_type(written, d.symbol.signature, receiver);
    return arrow ? lang::reached_type(written, declared, *arrow) : declared;
  };
  const auto holds = [](SymbolKind kind) { return kind == SymbolKind::field || kind == SymbolKind::variable || kind == SymbolKind::constant; };
  if (!dotted && !at.type.empty()) {
    // Types of one name in different files are different types: the use's own file's is meant,
    // and where none is there, the others must agree.
    std::vector<const Definition*> fields;
    for (const Definition& d : found) {
      if (!holds(d.symbol.kind)) continue;
      const std::string scope = scope_of(d.symbol.qualified, receiver);
      if (!scope.empty() && (scope == at.type || derives(at.type, scope))) fields.push_back(&d);
    }
    if (std::any_of(fields.begin(), fields.end(), [&](const Definition* d) { return d->file == at.file; })) {
      std::erase_if(fields, [&](const Definition* d) { return d->file != at.file; });
    }
    if (!fields.empty()) {
      std::string type = reached(*fields.front());
      for (const Definition* d : fields) {
        if (reached(*d) != type) return {};
      }
      return type;
    }
  }
  const auto agreed = [&](bool fields) {
    std::string type;
    for (const Definition& d : found) {
      if (!holds(d.symbol.kind)) continue;
      const bool field = d.symbol.kind == SymbolKind::field || is_type(scope_of(d.symbol.qualified, receiver));
      if (field != fields) continue;
      std::string one = reached(d);
      if (one.empty() || (!type.empty() && one != type)) return std::string();
      type = std::move(one);
    }
    return type;
  };
  if (!dotted) {
    if (std::string type = agreed(false); !type.empty()) return type;
  }
  return agreed(true);
}

std::string Resolver::member_type(std::string_view type, std::string_view name, core::Language language, const Located* own) {
  std::string declared;
  std::vector<Definition> members;
  for (const Definition& d : named(name)) {
    const SymbolKind kind = d.symbol.kind;
    if (kind != SymbolKind::field && kind != SymbolKind::variable && kind != SymbolKind::constant && kind != SymbolKind::method &&
        kind != SymbolKind::function) {
      continue;
    }
    if (!one_family(d.file->record.language, language)) continue;
    const std::string scope = scope_of(d.symbol.qualified, name);
    if (scope.empty() || !(compatible(scope, type) || derives(type, scope))) continue;
    members.push_back(d);
  }
  // As in receiver_type: a type of the name in the use's own file is the one meant.
  if (own != nullptr && std::any_of(members.begin(), members.end(), [&](const Definition& d) { return d.file == own; })) {
    std::erase_if(members, [&](const Definition& d) { return d.file != own; });
  }
  for (const Definition& d : members) {
    // A definition outside its type (`R T::name()`) and one the signature does not type say nothing.
    std::string one = lang::declared_type(d.file->record.language, d.symbol.signature, name);
    if (one.empty()) continue;
    if (!declared.empty() && one != declared) return {};
    declared = std::move(one);
  }
  return declared;
}

std::string Resolver::function_type(std::string_view name, core::Language language) {
  std::string declared;
  for (const Definition& d : named(name)) {
    if (d.symbol.kind != SymbolKind::function || !one_family(d.file->record.language, language)) continue;
    std::string one = lang::declared_type(d.file->record.language, d.symbol.signature, name);
    if (one.empty()) continue;
    if (!declared.empty() && one != declared) return {};
    declared = std::move(one);
  }
  return declared;
}

namespace {

// A chain's segment less its `()` and `[]`, which are returned in order.
std::string_view applied(std::string_view segment, std::string& marks) {
  marks.clear();
  while (segment.ends_with("()") || segment.ends_with("[]")) {
    marks.insert(marks.begin(), segment[segment.size() - 2]);
    segment.remove_suffix(2);
  }
  return segment;
}

}  // namespace

std::string Resolver::chain_type(std::string_view chain, const Place& at, core::Language language) {
  std::string declared;
  std::string marks;
  bool first = true;
  for (std::size_t from = 0, steps = 0; from <= chain.size(); ++steps) {
    if (steps == max_steps) return {};
    const std::size_t cut = std::min(chain.find('\x1f', from), chain.size());
    std::string_view segment = applied(chain.substr(from, cut - from), marks);
    from = cut + 1;
    // The first `()` of a name called is its return type, which its declared type already says.
    std::size_t mark = 0;
    if (first) {
      first = false;
      if (segment == "this") {
        if (at.type.empty()) return {};
        declared = at.type + "*";
      } else if (segment.starts_with('@')) {
        declared = segment.substr(1);
      } else if (!marks.empty() && marks[0] == '(') {
        mark = 1;
        if (segment == "shared_from_this" && !at.type.empty()) {
          declared = "std::shared_ptr<" + at.type + ">";
        } else {
          if (!at.type.empty()) declared = member_type(at.type, segment, language, at.file);
          if (declared.empty()) declared = function_type(segment, language);
        }
      } else {
        declared = receiver_type(segment, std::nullopt, at, language);
      }
    } else {
      const bool arrow = segment.starts_with("->");
      segment.remove_prefix(arrow ? 2 : 1);
      const std::string type = lang::reached_type(language, declared, arrow);
      if (type.empty()) return {};
      declared = member_type(type, segment, language, at.file);
      if (!marks.empty() && marks[0] == '(') mark = 1;
    }
    for (; mark < marks.size() && !declared.empty(); ++mark) {
      if (marks[mark] != '[') return {};  // a value called: what it returns is not followed
      declared = lang::element_type(language, declared);
    }
    if (declared.empty()) return {};
  }
  return declared;
}

namespace {

// Whether a definition matched by name might be what a call calls. Only what plainly cannot be is
// ruled out: a field, variable or constant of a C or C++ type that holds no function may still be
// of an alias for one, so only scalars, strings and containers are known not to.
bool may_be_called(const Definition& d) {
  switch (d.symbol.kind) {
    case SymbolKind::namespace_:
    case SymbolKind::module:
    case SymbolKind::heading:
    case SymbolKind::enum_:
    case SymbolKind::interface:
    case SymbolKind::trait:
    case SymbolKind::impl:
      return false;
    case SymbolKind::field:
    case SymbolKind::variable:
    case SymbolKind::constant:
      break;
    default:
      return true;
  }
  const core::Language language = d.file->record.language;
  if (!c_family(language)) return true;
  std::string declared = lang::declared_type(language, d.symbol.signature, d.symbol.name);
  for (const std::string_view word : {"static ", "inline ", "constexpr ", "mutable ", "const ", "volatile ", "unsigned ", "signed "}) {
    while (declared.starts_with(word)) declared.erase(0, word.size());
  }
  if (declared.starts_with("std::")) declared.erase(0, 5);
  const std::size_t open = declared.find('<');
  const std::string head = declared.substr(0, open);
  static constexpr std::string_view kPlain[] = {
      "bool",     "char",    "short",    "int",           "long",          "float",    "double",   "size_t",   "ssize_t",     "int8_t",
      "int16_t",  "int32_t", "int64_t",  "uint8_t",       "uint16_t",      "uint32_t", "uint64_t", "string",   "string_view", "vector",
      "array",    "map",     "set",      "unordered_map", "unordered_set", "deque",    "list",     "optional", "atomic",      "long long",
      "unsigned", "char8_t", "char16_t", "char32_t",      "wchar_t",       "byte",     "pair",     "tuple",
  };
  return std::find(std::begin(kPlain), std::end(kPlain), head) == std::end(kPlain);
}

}  // namespace

Sure Resolver::judge(const Use& use, Candidates& set, std::size_t which) {
  const Sure sure = judge_form(use, set, which);
  if (sure != Sure::by_name || !use.call) return sure;
  const Candidate& c = set.all[which];
  return std::any_of(c.definitions.begin(), c.definitions.end(), may_be_called) ? sure : Sure::ruled_out;
}

Sure Resolver::judge_form(const Use& use, Candidates& set, std::size_t which) {
  const Candidate& c = set.all[which];
  const core::Language language = use.file->record.language;
  if (c.own != nullptr && c.own != use.file) return Sure::ruled_out;
  // A name reaches definitions in its own language family only (the LDC's ruling on (c)).
  if (std::none_of(c.definitions.begin(), c.definitions.end(), [&](const Definition& d) { return one_family(d.file->record.language, language); }))
    return Sure::ruled_out;
  // Production code never calls into its tests: a definition only the tests hold is theirs.
  if (core::origin(use.file->record.path) != core::Origin::test &&
      std::all_of(c.definitions.begin(), c.definitions.end(), [](const Definition& d) { return core::origin(d.file->record.path) == core::Origin::test; }))
    return Sure::ruled_out;
  // A CMake target's name is the whole build's: a CMake file's use of it is its, unless the build
  // has more than one target of the name.
  if (language == core::Language::cmake && c.definitions.front().symbol.kind == SymbolKind::target) {
    const auto targets = std::count_if(set.all.begin(), set.all.end(), [](const Candidate& o) {
      return o.definitions.front().file->record.language == core::Language::cmake && o.definitions.front().symbol.kind == SymbolKind::target;
    });
    return targets == 1 ? Sure::resolved : Sure::by_name;
  }
  // A file holding its own declaration of the name means that one by it.
  if (c.own == nullptr && std::any_of(set.all.begin(), set.all.end(), [&](const Candidate& o) { return o.own == use.file; })) return Sure::ruled_out;
  switch (use.form) {
    case OccurrenceForm::local:
      return Sure::ruled_out;
    case OccurrenceForm::unknown:
      return c.member ? Sure::by_name : Sure::ruled_out;
    case OccurrenceForm::typed:
      return c.member ? through(use.via, use, set, which, false) : Sure::ruled_out;
    case OccurrenceForm::qualified:
      return scoped(use.via, use, set, which);
    case OccurrenceForm::member:
    case OccurrenceForm::pointed: {
      // `module.f()` is how a script reaches a function; in C and C++ only a member is reached so.
      if (!c.member) return c_family(language) ? Sure::ruled_out : Sure::by_name;
      const Place at = place(use);
      if (use.via == "this" || use.via == "self") return at.type.empty() ? Sure::by_name : through(at.type, use, set, which, false);
      const bool arrow = use.form == OccurrenceForm::pointed;
      std::string via(use.via);
      if (via.find('\x1f') != std::string::npos || via.ends_with(')') || via.ends_with(']')) {
        const std::string declared = chain_type(via, at, language);
        if (const std::string type = lang::reached_type(language, declared, arrow); !type.empty()) return through(type, use, set, which, false);
        // A chain not followed: its last step read as a member of something, as before chains.
        const std::size_t last = via.rfind('\x1f');
        if (last == std::string::npos || via.ends_with(')') || via.ends_with(']')) return Sure::by_name;
        via = "." + via.substr(last + (via.compare(last + 1, 2, "->") == 0 ? 3 : 2));
      }
      const std::string type = receiver_type(via, arrow, at, language);
      if (!type.empty()) return through(type, use, set, which, false);
      if (!c_family(language) && !use.via.starts_with('.')) return scoped(use.via, use, set, which);  // `Type.name`
      return Sure::by_name;
    }
    case OccurrenceForm::bare:
      return bare(use, set, which);
  }
  return Sure::by_name;
}

std::string scoped_miss(const store::Snapshot& snapshot, Resolver& resolver, std::string_view target, std::string_view name) {
  std::string_view scope = target.substr(0, target.size() - name.size());
  if (scope.ends_with("::")) {
    scope.remove_suffix(2);
  } else if (scope.ends_with('.')) {
    scope.remove_suffix(1);
  }
  if (scope.empty()) return {};
  const std::string_view scope_name = last_part(scope);
  for (const Definition& d : definitions_named(snapshot, scope)) {
    if (!holds_members(d.symbol.kind) || d.symbol.name != scope_name || !ends_scoped(d.symbol.qualified, scope)) continue;
    const std::vector<core::Symbol>& symbols = resolver.symbols(d.file);
    std::vector<std::string_view> members;
    for (std::size_t i = 0; i < symbols.size(); ++i) {
      if (symbols[i].qualified != d.symbol.qualified || symbols[i].span.first_line != d.symbol.span.first_line) continue;
      for (const core::Symbol& m : symbols) {
        if (m.parent == static_cast<std::int32_t>(i) && std::find(members.begin(), members.end(), m.name) == members.end()) members.push_back(m.name);
      }
      break;
    }
    std::string text = "no definition named " + std::string(target) + "; " + std::string(d.symbol.qualified) + "  (" + std::string(d.file->record.path) + ":" +
                       std::to_string(d.symbol.span.first_line) + ") has ";
    if (members.empty()) return text + "no members\n";
    text += std::to_string(members.size()) + (members.size() == 1 ? " member: " : " members: ");
    for (std::size_t k = 0; k < members.size() && k < max_members; ++k) text += (k == 0 ? "" : ", ") + std::string(members[k]);
    if (members.size() > max_members) text += ", ...";
    return text + "\n";
  }
  return {};
}

std::string left_out_text(std::size_t n, bool calls, std::string_view name, bool others) {
  std::string text = std::to_string(n) + (calls ? (n == 1 ? " call" : " calls") : (n == 1 ? " reference" : " references"));
  if (!others) return text + " to something else named `" + std::string(name) + "` left out";
  return text + (n == 1 ? " to another `" : " to other `") + std::string(name) + (n == 1 ? "`" : "`s") + " left out";
}

namespace {

// The innermost definition whose lines hold `line`, or null.
const core::Symbol* innermost(const std::vector<core::Symbol>& symbols, std::uint32_t line) {
  const core::Symbol* found = nullptr;
  for (const core::Symbol& s : symbols) {
    if (line < s.span.first_line || line > s.span.last_line) continue;
    if (found == nullptr || s.span.last_line - s.span.first_line <= found->span.last_line - found->span.first_line) found = &s;
  }
  return found;
}

bool callable(SymbolKind kind) { return kind == SymbolKind::function || kind == SymbolKind::method; }

// The type a constructor candidate constructs, a candidate of the same name in `set`: the class
// whose name is the last part of the constructor's scope.
std::optional<std::size_t> constructed(const Candidates& set, std::size_t which, std::string_view name) {
  const Candidate& c = set.all[which];
  if (c.definitions.empty() || !callable(c.definitions.front().symbol.kind) || last_part(c.scope) != name) return std::nullopt;
  for (std::size_t i = 0; i < set.all.size(); ++i) {
    const Candidate& t = set.all[i];
    if (t.definitions.empty()) continue;
    const SymbolKind kind = t.definitions.front().symbol.kind;
    if ((kind == SymbolKind::class_ || kind == SymbolKind::struct_ || kind == SymbolKind::union_) && clean(t.qualified) == c.scope) return i;
  }
  return std::nullopt;
}

// A field declared as the type `name` names, not through a pointer or a wrapper: its member
// initialiser calls the type's constructor.
bool holds_by_value(core::Language language, const core::Symbol& field, std::string_view name) {
  std::string declared = lang::declared_type(language, field.signature, field.name);
  for (const std::string_view word : {"mutable ", "const "}) {
    if (declared.starts_with(word)) declared.erase(0, word.size());
  }
  while (!declared.empty() && declared.back() == ' ') declared.pop_back();
  return declared == name || (declared.size() > name.size() + 2 && declared.ends_with(name) && declared.substr(declared.size() - name.size() - 2, 2) == "::");
}

}  // namespace

Judged judged_uses(const store::Snapshot& snapshot, Resolver& resolver, Candidates& set, const std::vector<std::size_t>& targets, std::string_view name,
                   bool calls_only, const std::vector<std::string>& paths) {
  Judged out;
  const auto passes_paths = [&](std::string_view path) {
    return paths.empty() || std::any_of(paths.begin(), paths.end(), [&](const std::string& f) { return path_matches(f, path); });
  };
  const auto add = [&](const Located* file, std::uint32_t line, Sure sure, std::size_t owner) {
    JudgedFile& entry = out.files[file->record.path];
    entry.file = file;
    entry.lines[sure == Sure::resolved ? 0 : sure == Sure::related ? 1 : 2].push_back(line);
    if (sure == Sure::resolved) entry.owners.push_back(owner);
  };
  // A constructor is called where its type is: `T(x)`, `N::T(x)`, a base's `: T(x)`; and by the
  // initialiser of a field declared as its type, which names only the field.
  std::vector<std::pair<std::size_t, std::size_t>> constructors;  // a target and its type
  if (targets.size() <= max_judged) {
    for (const std::size_t target : targets) {
      if (const auto type = constructed(set, target, name)) constructors.emplace_back(target, *type);
    }
  }
  struct Field {
    std::string name;
    std::string owner;  // the type it is a field of
    core::Language language;
    Sure sure;
    std::size_t target;
  };
  std::vector<Field> fields;
  for (std::size_t s = 0; s < snapshot.segments().size(); ++s) {
    const store::SegmentReader& reader = snapshot.segments()[s];
    for (const store::Reference& r : reader.references(name)) {
      const bool call = r.role == core::OccurrenceRole::call;
      if (calls_only && !call && constructors.empty()) continue;
      const Located* file = snapshot.find(reader.file(r.file).path);
      if (file == nullptr || file->segment != s || file->index != r.file) continue;
      const Use use{file, r.line, r.form, r.via, call};
      if (!call) {
        for (const auto& [target, type] : constructors) {
          const core::Symbol* field = innermost(resolver.symbols(file), r.line);
          if (field == nullptr || field->kind != SymbolKind::field || !holds_by_value(file->record.language, *field, name)) continue;
          const Sure sure = resolver.judge(use, set, type);
          if (sure != Sure::ruled_out) {
            fields.push_back({std::string(field->name), clean(scope_of(field->qualified, field->name)), file->record.language, sure, target});
          }
        }
        if (calls_only) continue;
      }
      const std::string_view path = file->record.path;
      if (!passes_paths(path)) continue;
      Sure sure = Sure::by_name;
      std::size_t owner = 0;
      if (targets.size() > max_judged) {
        if (r.form == core::OccurrenceForm::local) sure = Sure::ruled_out;
      } else if (!targets.empty()) {
        sure = Sure::ruled_out;
        for (const std::size_t target : targets) {
          sure = std::max(sure, resolver.judge(use, set, target));
          owner = target;
          if (sure == Sure::resolved) break;
        }
        for (std::size_t k = 0; call && sure != Sure::resolved && k < constructors.size(); ++k) {
          const Sure through = resolver.judge(use, set, constructors[k].second);
          if (through > sure) {
            sure = through;
            owner = constructors[k].first;
          }
        }
      }
      if (sure == Sure::ruled_out) {
        ++out.left_out;
        continue;
      }
      add(file, r.line, sure, owner);
    }
  }
  // Each field's initialisers: calls of its name in a constructor of the type it is a field of.
  std::set<std::pair<std::string, std::string>> done;
  for (const Field& f : fields) {
    if (!done.emplace(f.name, f.owner).second) continue;
    const std::string_view type_name = last_part(f.owner);
    for (std::size_t s = 0; s < snapshot.segments().size(); ++s) {
      const store::SegmentReader& reader = snapshot.segments()[s];
      for (const store::Reference& r : reader.references(f.name)) {
        if (r.role != core::OccurrenceRole::call || r.form != OccurrenceForm::bare) continue;
        const Located* file = snapshot.find(reader.file(r.file).path);
        if (file == nullptr || file->segment != s || file->index != r.file || !one_family(file->record.language, f.language)) continue;
        if (!passes_paths(file->record.path)) continue;
        const core::Symbol* in = innermost(resolver.symbols(file), r.line);
        if (in == nullptr || !callable(in->kind) || in->name != type_name || clean(scope_of(in->qualified, in->name)) != f.owner) continue;
        add(file, r.line, f.sure, f.target);
      }
    }
  }
  return out;
}

}  // namespace argus::query

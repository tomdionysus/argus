//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/map.h"

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

#include "argus/core/classify.h"
#include "argus/lang/project.h"

namespace argus::query {

namespace {

std::string span_of(const core::Span& span) {
  if (span.first_line == span.last_line) return std::to_string(span.first_line);
  return std::to_string(span.first_line) + "-" + std::to_string(span.last_line);
}

constexpr std::size_t kPrincipal = 4;      // principal symbols named on a line
constexpr std::size_t kVendoredNamed = 6;  // directories named on a vendored tree's line

std::string counted(std::size_t n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

// The definitions a file is known by: those outside any type or function, not namespaces,
// modules, headings, impl blocks, or methods, which their class stands for wherever they are
// defined.
bool principal_kind(core::SymbolKind kind) {
  switch (kind) {
    case core::SymbolKind::namespace_:
    case core::SymbolKind::module:
    case core::SymbolKind::heading:
    case core::SymbolKind::field:
    case core::SymbolKind::method:
    case core::SymbolKind::impl:
      return false;
    default:
      return true;
  }
}

// Types say the most, then what runs, then values, whose names are the likeliest to be met by chance.
int tier_of(core::SymbolKind kind) {
  switch (kind) {
    case core::SymbolKind::class_:
    case core::SymbolKind::struct_:
    case core::SymbolKind::union_:
    case core::SymbolKind::enum_:
    case core::SymbolKind::interface:
    case core::SymbolKind::trait:
    case core::SymbolKind::type:
    case core::SymbolKind::alias:
      return 0;
    case core::SymbolKind::variable:
    case core::SymbolKind::constant:
      return 2;
    default:
      return 1;
  }
}

struct Standing {
  int tier = 2;
  std::size_t uses = 0;  // live files that use the name
};

std::vector<std::string> principal_names(const std::vector<core::Symbol>& symbols, std::unordered_map<std::string, Standing>& standing) {
  std::vector<bool> outer(symbols.size(), false);
  std::vector<std::string> names;
  for (std::size_t i = 0; i < symbols.size(); ++i) {
    const auto parent = symbols[i].parent;
    outer[i] = parent < 0 || (static_cast<std::size_t>(parent) < i && outer[static_cast<std::size_t>(parent)] &&
                              symbols[static_cast<std::size_t>(parent)].kind == core::SymbolKind::namespace_);
    if (outer[i] && principal_kind(symbols[i].kind) && std::find(names.begin(), names.end(), symbols[i].name) == names.end()) {
      names.push_back(symbols[i].name);
    }
    if (outer[i] && principal_kind(symbols[i].kind)) {
      auto [it, added] = standing.try_emplace(symbols[i].name, Standing{tier_of(symbols[i].kind), 0});
      if (!added) it->second.tier = std::min(it->second.tier, tier_of(symbols[i].kind));
    }
  }
  return names;
}

// By tier, then the most used, then in the order they were met.
std::string ranked(const std::vector<std::string>& names, const std::unordered_map<std::string, Standing>& uses) {
  std::vector<std::size_t> order(names.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    const Standing& x = uses.at(names[a]);
    const Standing& y = uses.at(names[b]);
    return x.tier != y.tier ? x.tier < y.tier : x.uses > y.uses;
  });
  std::string out;
  for (std::size_t i = 0; i < order.size() && i < kPrincipal; ++i) out += (i == 0 ? ": " : ", ") + names[order[i]];
  return out;
}

struct Node {
  std::map<std::string, Node> directories;
  std::vector<std::pair<std::string, std::string>> files;  // name, what it is
  std::size_t file_count = 0;
  std::vector<std::string> names;  // principal, in the order met
  bool vendored = false;           // one line: its directories are named and not entered
};

struct Entry {
  std::size_t depth = 0;
  bool directory = false;
  std::string name;
  std::string what;
  std::string path;  // from the root, without a / after it
};

void flatten(const Node& node, std::size_t depth, const std::string& prefix, const std::unordered_map<std::string, Standing>& uses, std::vector<Entry>& out) {
  for (const auto& [name, child] : node.directories) {
    if (child.vendored) {
      std::string what = "vendored, " + counted(child.file_count, "file", "files");
      std::size_t named = 0;
      for (const auto& [held, unused] : child.directories) {
        if (named == kVendoredNamed) break;
        what += (named++ == 0 ? ": " : ", ") + held + "/";
      }
      if (child.directories.size() > named) what += ", and " + std::to_string(child.directories.size() - named) + " more";
      out.push_back({depth, true, name + "/", std::move(what), prefix + name});
      continue;
    }
    out.push_back({depth, true, name + "/", counted(child.file_count, "file", "files") + ranked(child.names, uses), prefix + name});
    flatten(child, depth + 1, prefix + name + "/", uses, out);
  }
  for (const auto& [name, what] : node.files) out.push_back({depth, false, name, what, prefix + name});
}

// What the root's LLMS.yaml says, when the index holds one.
struct ProjectTier {
  bool present = false;
  std::optional<lang::Project> project;
  std::string error;
};

ProjectTier read_tier(port::Files& files, const std::string& root, const store::Snapshot& snapshot) {
  ProjectTier tier;
  if (snapshot.find("LLMS.yaml") == nullptr) return tier;
  tier.present = true;
  const auto bytes = files.read(root + "/LLMS.yaml", lang::max_project_bytes + 1);
  if (!bytes) {
    tier.error = "it cannot be read";
    return tier;
  }
  tier.project = lang::read_project(*bytes, tier.error);
  return tier;
}

// The lines the project tier puts before the tree: the project, then its components.
std::vector<std::string> tier_lines(const ProjectTier& tier, const std::function<bool(const std::string&)>& holds_file,
                                    const std::function<bool(const std::string&)>& holds_directory) {
  std::vector<std::string> lines;
  if (!tier.present) return lines;
  if (!tier.project) {
    lines.push_back("LLMS.yaml: not read: " + tier.error);
    return lines;
  }
  const lang::Project& p = *tier.project;
  if (!p.name.empty()) {
    std::string line = p.name;
    std::string facts;
    for (const std::string* f : {&p.kind, &p.status, &p.version}) {
      if (!f->empty()) facts += (facts.empty() ? "" : ", ") + *f;
    }
    if (!facts.empty()) line += " (" + facts + ")";
    if (!p.description.empty()) line += ": " + p.description;
    lines.push_back(std::move(line));
  }
  if (p.components.empty()) return lines;
  lines.emplace_back("components, from LLMS.yaml:");
  std::vector<std::pair<std::string, std::string>> rows;
  std::size_t width = 0;
  for (const lang::Component& c : p.components) {
    std::string where;
    std::string note;
    if (!c.inside) {
      where = c.path;
      note = " (outside the project)";
    } else if (!c.path.empty() && holds_file(c.path)) {
      where = c.path;
    } else {
      where = c.path.empty() ? "./" : c.path + "/";
      if (!holds_directory(c.path)) note = " (nothing indexed there)";
    }
    std::string what = c.name;
    if (!c.description.empty()) what += (what.empty() ? "" : ": ") + c.description;
    width = std::max(width, where.size());
    rows.emplace_back(std::move(where), what + note);
  }
  for (const auto& [where, what] : rows) lines.push_back("  " + where + std::string(width + 2 - where.size(), ' ') + what);
  return lines;
}

MapOutcome map_tree(const store::Snapshot& snapshot, const MapRequest& request, const ProjectTier& tier) {
  MapOutcome out;
  std::string path = request.path;
  while (!path.empty() && path.back() == '/') path.pop_back();
  const std::string prefix = path.empty() ? std::string() : path + "/";

  // Each file's principal names, and how many live files use each. A vendored tree below the
  // path asked for is one line, and its names stand for nothing above it; a path inside one is
  // mapped like any other.
  const bool inside_vendored = core::origin(prefix + "x") == core::Origin::vendored;
  struct Seen {
    const store::Snapshot::Located* file;
    std::vector<core::Symbol> symbols;
    std::vector<std::string> names;
    bool vendored = false;
  };
  std::vector<Seen> seen;
  std::unordered_map<std::string, Standing> uses;
  for (const auto* file : snapshot.files()) {
    if (file->record.path.compare(0, prefix.size(), prefix) != 0) continue;
    Seen s{file, {}, {}, !inside_vendored && core::origin(file->record.path) == core::Origin::vendored};
    if (file->record.kind == core::FileKind::structured) {
      s.symbols = snapshot.segments()[file->segment].file_symbols(file->index);
      if (!s.vendored) s.names = principal_names(s.symbols, uses);
    }
    seen.push_back(std::move(s));
  }
  if (seen.empty()) {
    out.error = "the index holds nothing under " + path + ": it is missing, outside the file set, or excluded";
    return out;
  }
  const auto live = snapshot.live_by_index();
  for (std::size_t k = 0; k < snapshot.segments().size(); ++k) {
    for (auto& [name, standing] : uses) {
      std::uint32_t last = UINT32_MAX;
      for (const auto& r : snapshot.segments()[k].references(name)) {
        if (r.file == last || r.file >= live[k].size() || live[k][r.file] == nullptr) continue;
        last = r.file;
        ++standing.uses;
      }
    }
  }

  Node top;
  std::map<std::string, std::size_t> languages;
  std::size_t symbol_count = 0;
  for (const auto& s : seen) {
    const store::FileRecord& record = s.file->record;
    const std::string language(core::language_name(record.language));
    std::string what;
    switch (record.kind) {
      case core::FileKind::binary:
        what = "binary";
        ++languages["binary"];
        break;
      case core::FileKind::text:
        what = "text";
        ++languages["text"];
        break;
      case core::FileKind::too_large:
        what = language + ", too large to parse";
        ++languages[language];
        break;
      default:
        what = language + ", " + counted(s.symbols.size(), "symbol", "symbols") + ranked(s.names, uses);
        ++languages[language];
        break;
    }
    symbol_count += s.symbols.size();
    const std::string rest(record.path.substr(prefix.size()));
    Node* node = &top;
    std::size_t at = 0;
    bool placed = false;
    for (std::size_t slash = rest.find('/'); slash != std::string::npos; slash = rest.find('/', at)) {
      const std::string part = rest.substr(at, slash - at);
      node = &node->directories[part];
      ++node->file_count;
      if (s.vendored && core::is_vendored_directory(part)) {
        node->vendored = true;
        const std::size_t next = rest.find('/', slash + 1);
        if (next != std::string::npos) node->directories[rest.substr(slash + 1, next - slash - 1)];
        placed = true;
        break;
      }
      for (const auto& name : s.names) {
        if (std::find(node->names.begin(), node->names.end(), name) == node->names.end()) node->names.push_back(name);
      }
      at = slash + 1;
    }
    if (!placed) node->files.emplace_back(rest.substr(at), std::move(what));
  }
  std::vector<std::pair<std::string, std::size_t>> by_count(languages.begin(), languages.end());
  std::stable_sort(by_count.begin(), by_count.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
  std::string heading = (path.empty() ? std::string(".") : path) + "/: " + counted(seen.size(), "file", "files") + " (";
  for (std::size_t i = 0; i < by_count.size(); ++i) heading += (i == 0 ? "" : ", ") + by_count[i].first + " " + std::to_string(by_count[i].second);
  heading += "), " + counted(symbol_count, "symbol", "symbols");
  out.ok = true;

  // The project tier: before the tree of the project, and a component's line after its own heading.
  std::vector<std::string> before;
  std::vector<std::string> after;
  std::unordered_map<std::string, std::string> marks;
  if (tier.project) {
    for (const lang::Component& c : tier.project->components) {
      if (!c.inside || c.name.empty()) continue;
      if (!path.empty() && c.path == path) after.push_back("component " + c.name + ", from LLMS.yaml" + (c.description.empty() ? "" : ": " + c.description));
      marks.emplace(c.path, c.name);
    }
  }
  if (path.empty()) {
    const auto holds_file = [&](const std::string& p) { return snapshot.find(p) != nullptr; };
    const auto holds_directory = [&](const std::string& p) {
      const std::string under = p.empty() ? std::string() : p + "/";
      return std::any_of(seen.begin(), seen.end(), [&](const Seen& s) { return s.file->record.path.compare(0, under.size(), under) == 0; });
    };
    before = tier_lines(tier, holds_file, holds_directory);
  }
  out.symbols = symbol_count;

  std::vector<Entry> entries;
  flatten(top, 1, prefix, uses, entries);
  std::size_t directory_depth = 0;
  std::size_t file_depth = 0;
  for (const auto& e : entries) (e.directory ? directory_depth : file_depth) = std::max(e.directory ? directory_depth : file_depth, e.depth);

  const auto visible = [&](const Entry& e, std::size_t directories_to, std::size_t files_to) {
    return e.directory ? e.depth <= directories_to : e.depth <= files_to && e.depth <= directories_to + 1;
  };
  const auto any_visible = [&](std::size_t directories_to, std::size_t files_to) {
    return std::any_of(entries.begin(), entries.end(), [&](const Entry& e) { return visible(e, directories_to, files_to); });
  };
  const auto render = [&](std::size_t directories_to, std::size_t files_to) {
    std::vector<bool> shown(entries.size());
    std::size_t width = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
      const Entry& e = entries[i];
      shown[i] = visible(e, directories_to, files_to);
      if (shown[i]) width = std::max(width, 2 * e.depth + e.name.size());
    }
    core::Answer answer(request.budget);
    for (const std::string& line : before) answer.line(line, 0);
    answer.line(heading, 0);
    for (const std::string& line : after) answer.line(line, 0);
    for (std::size_t i = 0; i < entries.size(); ++i) {
      if (!shown[i]) {
        answer.omit(1);
        continue;
      }
      const Entry& e = entries[i];
      std::string line = std::string(2 * e.depth, ' ') + e.name;
      line += std::string(width + 2 - line.size(), ' ') + e.what;
      if (const auto mark = marks.find(e.path); mark != marks.end()) line += "  [" + mark->second + "]";
      answer.line(line);
    }
    return answer;
  };
  core::Answer answer = render(directory_depth, file_depth);
  // Each cut gives up a level, but never the last: when the top level overflows, it is cut in order.
  while (answer.full()) {
    const std::size_t directories_to = file_depth > 0 ? directory_depth : directory_depth - std::min<std::size_t>(directory_depth, 1);
    const std::size_t files_to = file_depth > 0 ? file_depth - 1 : 0;
    if ((directories_to == directory_depth && files_to == file_depth) || !any_visible(directories_to, files_to)) break;
    directory_depth = directories_to;
    file_depth = files_to;
    answer = render(directory_depth, file_depth);
  }
  out.text = answer.finish("map of a subdirectory");
  return out;
}

}  // namespace

MapOutcome map(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const MapRequest& request) {
  MapOutcome out;
  const auto* file = request.path.empty() ? nullptr : snapshot.find(request.path);
  if (file == nullptr) return map_tree(snapshot, request, read_tier(files, root, snapshot));
  out.ok = true;
  const store::FileRecord& record = file->record;
  const std::string path(record.path);
  const std::string language(core::language_name(record.language));
  switch (record.kind) {
    case core::FileKind::binary:
      out.text = path + ": binary, not searched\n";
      return out;
    case core::FileKind::text:
      out.text = path + ": text, no outline; grep searches it\n";
      return out;
    case core::FileKind::too_large:
      out.text = path + ": " + language + ", too large to parse, no outline; grep searches it\n";
      return out;
    default:
      break;
  }

  const std::vector<core::Symbol> symbols = snapshot.segments()[file->segment].file_symbols(file->index);
  out.symbols = symbols.size();
  if (symbols.empty()) {
    out.text = path + ": " + language + ", no definitions\n";
    return out;
  }
  // The parser gives a parent before its children.
  std::vector<std::size_t> depth(symbols.size(), 0);
  std::size_t deepest = 0;
  std::size_t width = 0;
  for (std::size_t i = 0; i < symbols.size(); ++i) {
    const auto parent = symbols[i].parent;
    if (parent >= 0 && static_cast<std::size_t>(parent) < i) depth[i] = depth[static_cast<std::size_t>(parent)] + 1;
    deepest = std::max(deepest, depth[i]);
    width = std::max(width, span_of(symbols[i].span).size());
  }
  std::vector<std::string> lines;
  for (std::size_t i = 0; i < symbols.size(); ++i) {
    const std::string span = span_of(symbols[i].span);
    const std::string& shown = symbols[i].signature.empty() ? symbols[i].qualified : symbols[i].signature;
    lines.push_back("  " + span + std::string(width - span.size() + 2 + 2 * depth[i], ' ') + shown);
  }
  const std::string heading = path + ": " + language + ", " + std::to_string(symbols.size()) + (symbols.size() == 1 ? " symbol" : " symbols");

  // The deepest level whose outline fits; if not even the top level does, it is cut in order.
  const auto outline_to = [&](std::size_t level) {
    core::Answer answer(request.budget);
    answer.line(heading, 0);
    for (std::size_t i = 0; i < symbols.size(); ++i) {
      if (depth[i] <= level) {
        answer.line(lines[i]);
      } else {
        answer.omit(1);
      }
    }
    return answer;
  };
  std::size_t level = deepest;
  core::Answer answer = outline_to(level);
  while (answer.full() && level > 0) answer = outline_to(--level);
  out.text = answer.finish("show of a symbol");
  return out;
}

}  // namespace argus::query

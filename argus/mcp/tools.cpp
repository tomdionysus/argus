//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/tools.h"

#include <initializer_list>
#include <string_view>
#include <vector>

#include "argus/mcp/call_log.h"
#include "argus/query/brief.h"
#include "argus/query/find.h"
#include "argus/query/grep.h"
#include "argus/query/map.h"
#include "argus/query/refs.h"
#include "argus/query/show.h"

namespace argus::mcp {

namespace {

constexpr std::string_view kRootArgument = "another tree to search: a path, or a name from config.yaml's trees; paths are then from its top";

Json text(std::string_view s) { return Json::string(std::string(s)); }

Json property(std::string_view type, std::string_view description) { return Json::object({{"type", text(type)}, {"description", text(description)}}); }

// A list argument, which also takes a lone string.
Json list_property(std::string_view description) {
  return Json::object({{"type", text("array")}, {"items", Json::object({{"type", text("string")}})}, {"description", text(description)}});
}

Json tool(std::string_view name, std::string_view description, std::vector<std::pair<std::string, Json>> properties, std::string_view required = {}) {
  properties.emplace_back("root", property("string", kRootArgument));
  properties.emplace_back("budget", property("integer", "answer size in tokens, default 800"));
  Json schema = Json::object({{"type", text("object")}, {"properties", Json::object(std::move(properties))}});
  if (!required.empty()) schema.set("required", Json::array({text(required)}));
  return Json::object({{"name", text(name)}, {"description", text(description)}, {"inputSchema", std::move(schema)}});
}

constexpr std::string_view kPaths = "only under these paths or globs (* ? within a directory, ** across), from the session's directory or root";

// Reads a call's arguments, refusing a name it does not know and a value of the wrong type.
class Arguments {
 public:
  Arguments(const std::string& tool, const Json& arguments, std::initializer_list<std::string_view> known) : _tool(tool), _arguments(arguments) {
    for (const auto& [name, value] : arguments.members()) {
      bool found = false;
      for (const std::string_view k : known) found = found || name == k;
      if (!found) refuse(name + " is not an argument of " + tool);
    }
  }

  bool ok() const { return _refused.empty(); }
  const std::string& refused() const { return _refused; }

  void string(std::string_view name, std::string& out, bool required) {
    const Json* value = _arguments.find(name);
    if (!value) {
      if (required) refuse(_tool + " needs " + std::string(name));
      return;
    }
    if (!value->is_string()) return refuse(std::string(name) + " is a string");
    out = value->text();
  }

  void strings(std::string_view name, std::vector<std::string>& out) {
    const Json* value = _arguments.find(name);
    if (!value) return;
    if (value->is_string()) {
      out.push_back(value->text());
      return;
    }
    if (!value->is_array()) return refuse(std::string(name) + " is a string or an array of them");
    for (const Json& item : value->items()) {
      if (!item.is_string()) return refuse(std::string(name) + " is a string or an array of them");
      out.push_back(item.text());
    }
  }

  void flag(std::string_view name, bool& out) {
    const Json* value = _arguments.find(name);
    if (!value) return;
    if (value->type() != Json::Type::boolean) return refuse(std::string(name) + " is true or false");
    out = value->as_bool();
  }

  void count(std::string_view name, std::size_t& out) {
    const Json* value = _arguments.find(name);
    if (!value) return;
    const auto n = value->as_integer();
    if (!n || *n < 0 || *n > 999999999) return refuse(std::string(name) + " is a whole number, 0 or more");
    out = static_cast<std::size_t>(*n);
  }

  void languages(std::vector<core::Language>& out) {
    std::vector<std::string> names;
    strings("lang", names);
    for (const auto& name : names) {
      const core::Language language = core::language_from_name(name);
      if (language == core::Language::none) return refuse("no language " + name);
      out.push_back(language);
    }
  }

  void refuse(std::string why) {
    if (_refused.empty()) _refused = std::move(why);
  }

 private:
  const std::string& _tool;
  const Json& _arguments;
  std::string _refused;
};

ToolCall refused(std::string why) {
  ToolCall call;
  call.refused = std::move(why);
  return call;
}

ToolCall answered(std::string text, bool error = false) {
  ToolCall call;
  call.result = ToolResult{.text = std::move(text), .error = error};
  return call;
}

}  // namespace

unsigned marks_of(const query::MapOutcome& out) { return out.symbols == 0 ? mark_empty : 0u; }
unsigned marks_of(const query::FindOutcome& out) { return (out.definitions + out.files == 0 ? mark_empty : 0u) | (out.fallback ? mark_fallback : 0u); }
unsigned marks_of(const query::ShowOutcome& out) { return out.shown == 0 ? mark_empty : 0u; }
unsigned marks_of(const query::BriefOutcome& out) { return (out.definitions == 0 ? mark_empty : 0u) | (out.name_only ? mark_name_only : 0u); }
unsigned marks_of(const query::RefsOutcome& out) { return (out.hits == 0 ? mark_empty : 0u) | (out.name_only ? mark_name_only : 0u); }
unsigned marks_of(const query::GrepOutcome& out) { return (out.matches == 0 ? mark_empty : 0u) | (out.fallback ? mark_fallback : 0u); }

Json tool_list() {
  return Json::array({
      tool("map", "Outline of a file (definitions with line spans and signatures) or a directory's tree with its principal symbols. Use before reading a file.",
           {{"path", property("string", "a file or directory; default the session's directory")}}),
      tool("find",
           "Definitions by name: whole names first ignoring case, then prefixes, then close matches. name* asks for a prefix; Scope::name or a.b "
           "narrows by qualified name. about ranks definitions by the words of their names, comments and bodies (so does a name of several words, "
           "or one that finds nothing). With neither, lists by kind or path.",
           {{"name", property("string", "the name")},
            {"about", property("string", "words describing what is wanted")},
            {"kind", list_property("function, method, class, struct, enum, ...")},
            {"lang", list_property("c, cpp, javascript, typescript, tsx, rust, python, shell, markdown, cmake, yaml")},
            {"path", list_property(kPaths)}}),
      tool("show", "Source of a definition by name, with the comments above it, or of a line span: path:line or path:first-last.",
           {{"target", property("string", "a name, or path:line, or path:first-last")}, {"path", list_property(kPaths)}}, "target"),
      tool("brief",
           "What to know before changing a definition, in one answer: where it is, its signature and comment, who calls it (or uses it, for a type), "
           "what it calls, what it overrides and what overrides it, its implementations, and the tests that use it. A name with several definitions "
           "lists them: narrow it by scope (Session::open) or path.",
           {{"name", property("string", "a name; Session::open or a.b narrows")}, {"path", list_property("only definitions under these paths or globs")}},
           "name"),
      tool("refs",
           "Uses of a name in the structured languages, by file, each labelled with its enclosing definition. A scoped target (Session::open) gives the "
           "uses resolved to it by receiver type, qualifier and scope, then those through a base type, then those matched by name only, and counts the uses of "
           "other definitions of "
           "the name it left out. kind narrows it: callers, callees (what the definitions call, each call with the definition it resolves to), "
           "implementations (types naming it as a base or interface), includes (target is a path: the files that include or import it).",
           {{"target", property("string", "a name (Session::open or a.b narrows), or a path for includes")},
            {"kind", Json::object({{"type", text("string")},
                                   {"enum", Json::array({text("uses"), text("callers"), text("callees"), text("implementations"), text("includes")})}})},
            {"path", list_property(kPaths)}},
           "target"),
      tool("grep",
           "Indexed full-text search over every source file, binary files excepted. Hits by file, each labelled with its enclosing definition. "
           "Default path: the session's directory.",
           {{"pattern", property("string", "a regular expression, or a string with literal")},
            {"literal", property("boolean", "the pattern is a string")},
            {"ignore_case", property("boolean", "ignore ASCII case")},
            {"context", property("integer", "lines shown around each match")},
            {"lang", list_property("only these languages")},
            {"path", list_property(kPaths)}},
           "pattern"),
  });
}

ToolCall Tools::call(const std::string& name, const Json& arguments) {
  // Read every argument before the index is touched.
  std::vector<std::string> paths;
  std::string root_named;
  std::size_t budget = core::default_budget;
  std::string target;
  query::MapRequest map;
  query::FindRequest find;
  query::RefsRequest refs;
  query::GrepRequest grep;
  if (name == "map") {
    Arguments a(name, arguments, {"path", "root", "budget"});
    std::string path = ".";
    a.string("path", path, false);
    a.string("root", root_named, false);
    a.count("budget", budget);
    if (!a.ok()) return refused(a.refused());
    paths.push_back(path);
  } else if (name == "find") {
    Arguments a(name, arguments, {"name", "about", "kind", "lang", "path", "root", "budget"});
    a.string("name", find.name, false);
    a.string("about", find.about, false);
    std::vector<std::string> kinds;
    a.strings("kind", kinds);
    for (const auto& k : kinds) {
      core::SymbolKind kind{};
      if (!core::symbol_kind_from_name(k, kind)) a.refuse("no kind " + k);
      find.kinds.push_back(kind);
    }
    a.languages(find.languages);
    a.strings("path", paths);
    a.string("root", root_named, false);
    a.count("budget", budget);
    if (!a.ok()) return refused(a.refused());
  } else if (name == "show") {
    Arguments a(name, arguments, {"target", "path", "root", "budget"});
    a.string("target", target, true);
    a.strings("path", paths);
    a.string("root", root_named, false);
    a.count("budget", budget);
    if (!a.ok()) return refused(a.refused());
  } else if (name == "brief") {
    Arguments a(name, arguments, {"name", "path", "root", "budget"});
    a.string("name", target, true);
    a.strings("path", paths);
    a.string("root", root_named, false);
    a.count("budget", budget);
    if (!a.ok()) return refused(a.refused());
  } else if (name == "refs") {
    Arguments a(name, arguments, {"target", "kind", "path", "root", "budget"});
    a.string("target", target, true);
    std::string kind = "uses";
    a.string("kind", kind, false);
    if (kind == "uses") {
      refs.kind = query::RefsKind::uses;
    } else if (kind == "callers") {
      refs.kind = query::RefsKind::callers;
    } else if (kind == "callees") {
      refs.kind = query::RefsKind::callees;
    } else if (kind == "implementations") {
      refs.kind = query::RefsKind::implementations;
    } else if (kind == "includes") {
      refs.kind = query::RefsKind::includes;
    } else {
      a.refuse("kind is uses, callers, callees, implementations or includes");
    }
    a.strings("path", paths);
    a.string("root", root_named, false);
    a.count("budget", budget);
    if (!a.ok()) return refused(a.refused());
  } else if (name == "grep") {
    Arguments a(name, arguments, {"pattern", "literal", "ignore_case", "context", "lang", "path", "root", "budget"});
    a.string("pattern", grep.pattern, true);
    a.flag("literal", grep.literal);
    a.flag("ignore_case", grep.ignore_case);
    a.count("context", grep.context);
    a.languages(grep.languages);
    a.strings("path", paths);
    if (paths.empty()) paths.push_back(".");
    a.string("root", root_named, false);
    a.count("budget", budget);
    if (!a.ok()) return refused(a.refused());
  } else {
    return refused("no tool named " + name);
  }

  std::string error;
  const auto indexed = _open(root_named, error);
  if (!indexed) return answered(error, true);
  const std::string& root = indexed->root;
  const store::Snapshot& snapshot = *indexed->snapshot;
  // Another root's paths are from its top, since the session's directory is not in it.
  const std::string& base = indexed->session ? _cwd : root;
  const auto relative = [&](std::string_view p) { return query::relative_filter(root, base, p); };
  const auto outside = [&](std::string_view p) { return answered(std::string(p) + " is outside " + root, true); };
  // Filters as the command line takes them: one naming the whole root clears the rest.
  std::vector<std::string> filters;
  for (const auto& p : paths) {
    const auto filter = relative(p);
    if (!filter) return outside(p);
    if (filter->empty()) {
      filters.clear();
      break;
    }
    filters.push_back(*filter);
  }

  bool ok = false;
  std::string answer;
  std::string why;
  unsigned marks = 0;
  if (name == "map") {
    map.path = relative(paths[0]).value_or("");
    map.budget = budget;
    auto out = query::map(_files, root, snapshot, map);
    marks = marks_of(out), ok = out.ok, answer = std::move(out.text), why = std::move(out.error);
  } else if (name == "find") {
    find.paths = std::move(filters);
    find.budget = budget;
    auto out = query::find(snapshot, find);
    marks = marks_of(out), ok = out.ok, answer = std::move(out.text), why = std::move(out.error);
  } else if (name == "show") {
    query::ShowRequest show{.target = target, .paths = std::move(filters), .budget = budget};
    // A span's path, like a filter, is given from the session's directory.
    if (auto span = query::parse_span(target)) {
      const auto path = relative(span->path);
      if (!path || path->empty()) return outside(span->path);
      show.target = *path + target.substr(span->path.size());
    }
    auto out = query::show(_files, root, snapshot, show);
    marks = marks_of(out), ok = out.ok, answer = std::move(out.text), why = std::move(out.error);
  } else if (name == "brief") {
    auto out = query::brief(_files, root, snapshot, {.name = target, .paths = std::move(filters), .budget = budget});
    marks = marks_of(out), ok = out.ok, answer = std::move(out.text), why = std::move(out.error);
  } else if (name == "refs") {
    refs.target = target;
    if (refs.kind == query::RefsKind::includes) {
      const auto path = relative(target);
      if (!path || path->empty()) return outside(target);
      refs.target = *path;
    }
    refs.paths = std::move(filters);
    refs.budget = budget;
    auto out = query::refs(_files, root, snapshot, refs);
    marks = marks_of(out), ok = out.ok, answer = std::move(out.text), why = std::move(out.error);
  } else {
    grep.paths = std::move(filters);
    grep.budget = budget;
    auto out = query::grep(_files, root, snapshot, grep);
    marks = marks_of(out), ok = out.ok, answer = std::move(out.text), why = std::move(out.error);
  }
  if (!ok) return answered(why, true);
  if (!indexed->stale.empty()) {
    answer = "the index could not be refreshed (" + indexed->stale + "); answering from it as it stands\n" + answer;
    marks |= mark_stale;
  }
  if (!indexed->session) answer = "root " + root + (indexed->head.empty() ? "" : " at " + indexed->head) + "\n" + answer;
  ToolCall call = answered(std::move(answer));
  call.result->marks = marks;
  call.result->root = root;
  return call;
}

}  // namespace argus::mcp

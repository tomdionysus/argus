//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// Python: classes, functions, methods, and assignments at module or class level. A decorated
// definition starts at its decorators. Function bodies are not entered.

#include <string>
#include <string_view>

#include "argus/lang/parser.h"
#include "argus/lang/walk.h"

namespace argus::lang {

namespace {

using core::SymbolKind;

bool python_identifier(std::string_view type, std::string_view, const char*) { return type == "identifier"; }

bool python_doc(std::string_view type, std::string_view) { return type == "comment"; }

constexpr Climb kPythonClimbs[] = {{"call", "function", true}, {"attribute", "attribute", false}};

constexpr Access kPythonAccesses[] = {{"attribute", "attribute", "object", AccessKind::member}};

const Grammar kPython{".", python_identifier, python_doc, kPythonClimbs, kPythonAccesses, "", "identifier", nullptr, nullptr, {}, {}, {}, nullptr, {}};

class Python : public Walk {
 public:
  Python(std::string_view source, core::Structure& out) : Walk(kPython, source, out) {}

  void block(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, bool in_class) {
    if (depth > max_nesting || ts_node_is_null(node)) return;
    const std::uint32_t count = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) statement(ts_node_named_child(node, i), depth + 1, parent, scope, in_class, TSNode{});
  }

  // Every import in the file, through the statements and blocks that can hold one.
  void imports(TSNode node, std::size_t depth) {
    if (depth > max_nesting || ts_node_is_null(node)) return;
    const std::string_view type = type_of(node);
    if (type == "import_statement") {
      for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) {
        TSNode name = ts_node_named_child(node, i);
        if (type_of(name) == "aliased_import") name = field(name, "name");
        if (!ts_node_is_null(name)) relate(core::RelationKind::import, one_line(text(name)), -1, name);
      }
      return;
    }
    if (type == "import_from_statement") {
      const TSNode module = field(node, "module_name");
      if (!ts_node_is_null(module)) relate(core::RelationKind::import, one_line(text(module)), -1, node);
      return;
    }
    if (type != "module" && type != "block" && !type.ends_with("_statement") && !type.ends_with("_clause") && !type.ends_with("_definition")) return;
    for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) imports(ts_node_named_child(node, i), depth + 1);
  }

 private:
  // Each base in a class's argument list as written; `Generic[T]` by what it subscripts.
  void bases(TSNode node, std::int32_t self) {
    const TSNode list = field(node, "superclasses");
    if (ts_node_is_null(list)) return;
    for (std::uint32_t i = 0; i < ts_node_named_child_count(list); ++i) {
      TSNode base = ts_node_named_child(list, i);
      if (type_of(base) == "subscript") base = field(base, "value");
      if (ts_node_is_null(base)) continue;
      const std::string_view type = type_of(base);
      if (type == "identifier" || type == "attribute") relate(core::RelationKind::base, one_line(text(base)), self, base);
    }
  }

  void statement(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, bool in_class, TSNode top) {
    const TSNode outer = ts_node_is_null(top) ? node : top;
    const std::string_view type = type_of(node);
    if (type == "decorated_definition") {
      const TSNode definition = field(node, "definition");
      if (!ts_node_is_null(definition)) statement(definition, depth + 1, parent, scope, in_class, node);
    } else if (type == "function_definition" || type == "class_definition") {
      const TSNode name = field(node, "name");
      const TSNode body = field(node, "body");
      if (ts_node_is_null(name)) return;
      const std::string named(text(name));
      const std::string qualified = qualify(scope, named);
      std::string signature = ts_node_is_null(body) ? one_line(text(outer)) : head(outer, body);
      if (signature.ends_with(':')) signature.pop_back();
      const bool is_class = type == "class_definition";
      const SymbolKind kind = is_class ? SymbolKind::class_ : in_class ? SymbolKind::method : SymbolKind::function;
      const std::int32_t self = add(kind, named, qualified, signature, node, std::nullopt, parent, outer);
      if (is_class && self >= 0) bases(node, self);
      if (is_class) block(body, depth, self, qualified, true);
    } else if (type == "expression_statement") {
      if (ts_node_named_child_count(node) == 0) return;
      const TSNode assignment = ts_node_named_child(node, 0);
      if (type_of(assignment) != "assignment") return;
      const TSNode left = field(assignment, "left");
      if (ts_node_is_null(left)) return;
      const std::string signature = one_line(first_line(text(node)));
      const SymbolKind kind = in_class ? SymbolKind::field : SymbolKind::variable;
      if (type_of(left) == "identifier") {
        const std::string named(text(left));
        add(kind, named, qualify(scope, named), signature, assignment, std::nullopt, parent);
        return;
      }
      if (type_of(left) != "pattern_list" && type_of(left) != "tuple_pattern") return;
      const std::uint32_t count = ts_node_named_child_count(left);
      for (std::uint32_t i = 0; i < count; ++i) {
        const TSNode target = ts_node_named_child(left, i);
        if (type_of(target) != "identifier") continue;
        const std::string named(text(target));
        add(kind, named, qualify(scope, named), signature, assignment, std::nullopt, parent);
      }
    }
  }
};

}  // namespace

void walk_python(std::string_view source, TSNode root, core::Structure& out) {
  Python python(source, out);
  python.imports(root, 0);
  python.block(root, 0, -1, "", false);
  python.occurrences(root);
}

}  // namespace argus::lang

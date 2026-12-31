//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// JavaScript, TypeScript and TSX: TypeScript's grammar is JavaScript's with types added, so one
// table reads all three. Function bodies are not entered.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "argus/lang/parser.h"
#include "argus/lang/walk.h"

namespace argus::lang {

namespace {

using core::SymbolKind;

bool script_identifier(std::string_view type, std::string_view, const char*) {
  return type == "identifier" || type == "property_identifier" || type == "private_property_identifier" || type == "type_identifier" ||
         type == "shorthand_property_identifier" || type == "shorthand_property_identifier_pattern";
}

bool script_doc(std::string_view type, std::string_view) { return type == "comment"; }

constexpr Climb kScriptClimbs[] = {{"call_expression", "function", true}, {"new_expression", "constructor", true}, {"member_expression", "property", false}};

constexpr Access kScriptAccesses[] = {{"member_expression", "property", "object", AccessKind::member}};

// The names a binding pattern binds: `x`, `x = 1`, `...x`, `{ x, y: z }`, `[x, y]`.
void bound(TSNode pattern, std::string_view source, std::vector<Local>& out, std::size_t depth) {
  if (ts_node_is_null(pattern) || depth > max_nesting || out.size() >= max_locals) return;
  const std::string_view type = type_of(pattern);
  if (type == "identifier" || type == "shorthand_property_identifier_pattern") {
    const auto from = ts_node_start_byte(pattern);
    const auto to = ts_node_end_byte(pattern);
    if (to > from && to <= source.size()) out.push_back(Local{std::string(source.substr(from, to - from)), {}, {}, false, {}});
  } else if (type == "assignment_pattern" || type == "object_assignment_pattern") {
    bound(field(pattern, "left"), source, out, depth + 1);
  } else if (type == "pair_pattern") {
    bound(field(pattern, "value"), source, out, depth + 1);
  } else if (type == "rest_pattern" || type == "object_pattern" || type == "array_pattern") {
    const std::uint32_t count = ts_node_named_child_count(pattern);
    for (std::uint32_t i = 0; i < count; ++i) bound(ts_node_named_child(pattern, i), source, out, depth + 1);
  }
}

// The locals a declaration, a parameter, a catch or a for-of or for-in declares. Their types are
// not kept: a receiver in a script is not typed from its local (that is call resolution's).
void script_declared(TSNode node, std::string_view source, std::vector<Local>& out) {
  const std::string_view type = type_of(node);
  if (type == "variable_declarator") {
    bound(field(node, "name"), source, out, 0);
  } else if (type == "required_parameter" || type == "optional_parameter") {
    bound(field(node, "pattern"), source, out, 0);
  } else if (type == "formal_parameters") {
    // JavaScript's parameters are the patterns themselves; TypeScript's are the two above.
    const std::uint32_t count = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) bound(ts_node_named_child(node, i), source, out, 0);
  } else if (type == "arrow_function") {
    bound(field(node, "parameter"), source, out, 0);  // `x => ...`, with no parentheses
  } else if (type == "catch_clause") {
    bound(field(node, "parameter"), source, out, 0);
  } else if (type == "for_in_statement" && !ts_node_is_null(field(node, "kind"))) {
    bound(field(node, "left"), source, out, 0);
  }
}

const Grammar kScript{".", script_identifier, script_doc, kScriptClimbs, kScriptAccesses, "this", "identifier", script_declared, nullptr, {}, {},
                      {},  nullptr,           {}};

bool is_function_value(std::string_view type) {
  return type == "arrow_function" || type == "function_expression" || type == "function" || type == "generator_function";
}

class Script : public Walk {
 public:
  Script(std::string_view source, core::Structure& out) : Walk(kScript, source, out) {}

  void statements(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope) {
    if (depth > max_nesting || ts_node_is_null(node)) return;
    const std::uint32_t count = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) statement(ts_node_named_child(node, i), depth + 1, parent, scope, TSNode{});
  }

 private:
  // `top` is what wraps the statement (`export`, `declare`), which its signature and span start at.
  void statement(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, TSNode top) {
    if (depth > max_nesting) return;
    const TSNode outer = ts_node_is_null(top) ? node : top;
    const std::string_view type = type_of(node);
    if (type == "import_statement") {
      TSNode source = field(node, "source");
      for (std::uint32_t i = 0; ts_node_is_null(source) && i < ts_node_named_child_count(node); ++i) {
        const TSNode child = ts_node_named_child(node, i);
        if (type_of(child) == "import_require_clause") source = field(child, "source");
      }
      if (!ts_node_is_null(source)) relate(core::RelationKind::import, unquote(source), -1, node);
    } else if (type == "export_statement") {
      const TSNode source = field(node, "source");
      if (!ts_node_is_null(source)) relate(core::RelationKind::import, unquote(source), -1, node);
      const TSNode declaration = field(node, "declaration");
      if (!ts_node_is_null(declaration)) return statement(declaration, depth + 1, parent, scope, outer);
      // A statement that exports declarations made elsewhere in the module names each of them; one
      // that re-exports from another module names nothing of this one.
      if (ts_node_is_null(source)) {
        for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) {
          const TSNode clause = ts_node_named_child(node, i);
          if (type_of(clause) != "export_clause") continue;
          for (std::uint32_t j = 0; j < ts_node_named_child_count(clause); ++j) {
            const TSNode name = field(ts_node_named_child(clause, j), "name");
            if (!ts_node_is_null(name)) relate(core::RelationKind::exports, std::string(text(name)), -1, node);
          }
        }
      }
      const TSNode value = field(node, "value");
      if (ts_node_is_null(value)) return;
      if (type_of(value) == "identifier") {
        relate(core::RelationKind::exports, std::string(text(value)), -1, node);
      } else if (is_function_value(type_of(value))) {
        add(SymbolKind::function, "default", qualify(scope, "default"), signature(outer, value), value, std::nullopt, parent, outer);
      } else if (type_of(value) == "class") {
        type_body(value, depth, parent, scope, outer);
      }
    } else if (type == "ambient_declaration") {
      if (ts_node_named_child_count(node) > 0) statement(ts_node_named_child(node, 0), depth + 1, parent, scope, outer);
    } else if (type == "expression_statement") {
      if (ts_node_named_child_count(node) == 0) return;
      const TSNode inner = ts_node_named_child(node, 0);
      if (type_of(inner) == "internal_module") return statement(inner, depth + 1, parent, scope, outer);
      if (type_of(inner) == "assignment_expression") bound(inner, parent, scope, outer);
    } else if (type == "function_declaration" || type == "generator_function_declaration" || type == "function_signature") {
      const TSNode name = field(node, "name");
      if (ts_node_is_null(name)) return;
      const std::string named(text(name));
      add(SymbolKind::function, named, qualify(scope, named), signature(outer, node), node, std::nullopt, parent, outer);
    } else if (type == "class_declaration" || type == "abstract_class_declaration" || type == "class" || type == "interface_declaration") {
      type_body(node, depth, parent, scope, outer);
    } else if (type == "type_alias_declaration") {
      const TSNode name = field(node, "name");
      if (ts_node_is_null(name)) return;
      const std::string named(text(name));
      add(SymbolKind::alias, named, qualify(scope, named), one_line(text(outer)), node, std::nullopt, parent, outer);
    } else if (type == "enum_declaration") {
      enumeration(node, parent, scope, outer);
    } else if (type == "internal_module" || type == "module") {
      const TSNode name = field(node, "name");
      const TSNode body = field(node, "body");
      if (ts_node_is_null(name)) return;
      std::string named(text(name));
      if (named.size() >= 2 && (named.front() == '"' || named.front() == '\'')) named = named.substr(1, named.size() - 2);
      const std::string qualified = qualify(scope, named);
      const SymbolKind kind = type == "internal_module" ? SymbolKind::namespace_ : SymbolKind::module;
      const std::string head_text = ts_node_is_null(body) ? one_line(text(outer)) : head(outer, body);
      const std::int32_t self = add(kind, named, qualified, head_text, node, std::nullopt, parent, outer);
      statements(body, depth, self, qualified);
    } else if (type == "lexical_declaration" || type == "variable_declaration") {
      declarators(node, parent, scope, outer, !ts_node_is_null(top) && type_of(top) == "export_statement");
    }
  }

  // A function's signature: what comes before its body, or all of it when it has none.
  std::string signature(TSNode outer, TSNode function) const {
    const TSNode body = field(function, "body");
    return ts_node_is_null(body) ? one_line(text(outer)) : head(outer, body);
  }

  // A class or interface and its members.
  void type_body(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, TSNode outer) {
    (void)depth;
    const TSNode body = field(node, "body");
    if (ts_node_is_null(body)) return;
    const TSNode name = field(node, "name");
    const std::string named = ts_node_is_null(name) ? "default" : std::string(text(name));
    const std::string qualified = qualify(scope, named);
    const SymbolKind kind = type_of(node) == "interface_declaration" ? SymbolKind::interface : SymbolKind::class_;
    const std::int32_t self = add(kind, named, qualified, head(outer, body), node, std::nullopt, parent, outer);
    if (self >= 0) heritage(node, self);
    const std::uint32_t count = ts_node_named_child_count(body);
    for (std::uint32_t i = 0; i < count; ++i) {
      const TSNode member = ts_node_named_child(body, i);
      const std::string_view type = type_of(member);
      const bool method = type == "method_definition" || type == "method_signature" || type == "abstract_method_signature";
      const bool data = type == "field_definition" || type == "public_field_definition" || type == "property_signature";
      if (!method && !data) continue;
      TSNode member_name = field(member, method || type != "field_definition" ? "name" : "property");
      if (ts_node_is_null(member_name)) continue;
      const std::string member_named(text(member_name));
      std::string member_signature = one_line(text(member));
      if (method) member_signature = signature(member, member);
      add(method ? SymbolKind::method : SymbolKind::field, member_named, qualify(qualified, member_named), member_signature, member, std::nullopt, self);
    }
  }

  void enumeration(TSNode node, std::int32_t parent, const std::string& scope, TSNode outer) {
    const TSNode name = field(node, "name");
    const TSNode body = field(node, "body");
    if (ts_node_is_null(name) || ts_node_is_null(body)) return;
    const std::string named(text(name));
    const std::string qualified = qualify(scope, named);
    const std::int32_t self = add(SymbolKind::enum_, named, qualified, head(outer, body), node, std::nullopt, parent, outer);
    const std::uint32_t count = ts_node_named_child_count(body);
    for (std::uint32_t i = 0; i < count; ++i) {
      const TSNode member = ts_node_named_child(body, i);
      const TSNode member_name = type_of(member) == "enum_assignment" ? field(member, "name") : member;
      if (ts_node_is_null(member_name) || type_of(member) == "comment") continue;
      const std::string member_named(text(member_name));
      add(SymbolKind::constant, member_named, qualify(qualified, member_named), one_line(text(member)), member, std::nullopt, self);
    }
  }

  // The bases a class extends and the interfaces it implements, or the interfaces an interface
  // extends. A base that is computed rather than named is left out.
  void heritage(TSNode node, std::int32_t self) {
    const auto named_base = [](std::string_view type) {
      return type == "identifier" || type == "member_expression" || type == "type_identifier" || type == "nested_type_identifier" || type == "generic_type";
    };
    const auto each = [&](TSNode clause, core::RelationKind kind) {
      for (std::uint32_t i = 0; i < ts_node_named_child_count(clause); ++i) {
        const TSNode type = ts_node_named_child(clause, i);
        if (named_base(type_of(type))) relate(kind, without_arguments(type), self, type);
      }
    };
    for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) {
      const TSNode clause = ts_node_named_child(node, i);
      const std::string_view type = type_of(clause);
      if (type == "extends_type_clause") each(clause, core::RelationKind::base);
      if (type != "class_heritage") continue;
      for (std::uint32_t k = 0; k < ts_node_named_child_count(clause); ++k) {
        const TSNode part = ts_node_named_child(clause, k);
        const std::string_view kind = type_of(part);
        if (kind == "implements_clause") {
          each(part, core::RelationKind::implements);
        } else if (kind == "extends_clause") {
          const TSNode value = field(part, "value");
          if (!ts_node_is_null(value) && named_base(type_of(value))) relate(core::RelationKind::base, without_arguments(value), self, value);
        } else if (named_base(kind)) {
          relate(core::RelationKind::base, without_arguments(part), self, part);
        }
      }
    }
  }

  // `require("x")` with a literal: CommonJS's import.
  void required(TSNode value, TSNode declarator) {
    if (ts_node_is_null(value) || type_of(value) != "call_expression" || text(field(value, "function")) != "require") return;
    const TSNode arguments = field(value, "arguments");
    if (ts_node_is_null(arguments) || ts_node_named_child_count(arguments) != 1) return;
    const TSNode source = ts_node_named_child(arguments, 0);
    if (type_of(source) == "string") relate(core::RelationKind::import, unquote(source), -1, declarator);
  }

  // `const f = () => ...` and its kin are functions bound to names; other bindings count only
  // when exported.
  void declarators(TSNode node, std::int32_t parent, const std::string& scope, TSNode outer, bool exported) {
    const bool constant = ts_node_child_count(node) > 0 && text(ts_node_child(node, 0)) == "const";
    const std::uint32_t count = ts_node_named_child_count(node);
    std::string prefix;
    for (std::uint32_t i = 0; i < count; ++i) {
      const TSNode declarator = ts_node_named_child(node, i);
      if (type_of(declarator) != "variable_declarator") continue;
      if (prefix.empty()) prefix = std::string(between(ts_node_start_byte(outer), ts_node_start_byte(declarator)));
      required(field(declarator, "value"), declarator);
      const TSNode name = field(declarator, "name");
      if (ts_node_is_null(name) || type_of(name) != "identifier") continue;
      const std::string named(text(name));
      const TSNode value = field(declarator, "value");
      if (!ts_node_is_null(value) && is_function_value(type_of(value))) {
        const TSNode body = field(value, "body");
        const std::string_view rest = ts_node_is_null(body) ? text(declarator) : between(ts_node_start_byte(declarator), ts_node_start_byte(body));
        add(SymbolKind::function, named, qualify(scope, named), one_line(prefix + std::string(rest)), declarator, std::nullopt, parent, outer);
      } else if (exported) {
        add(constant ? SymbolKind::constant : SymbolKind::variable, named, qualify(scope, named), one_line(prefix + std::string(first_line(text(declarator)))),
            declarator, std::nullopt, parent, outer);
      }
    }
  }

  // `module.exports.run = function () {}`: a function bound to a name by assignment.
  void bound(TSNode assignment, std::int32_t parent, const std::string& scope, TSNode outer) {
    const TSNode left = field(assignment, "left");
    const TSNode right = field(assignment, "right");
    if (ts_node_is_null(left) || ts_node_is_null(right) || !is_function_value(type_of(right))) return;
    const std::string_view left_type = type_of(left);
    TSNode name = left;
    if (left_type == "member_expression") {
      name = field(left, "property");
    } else if (left_type != "identifier") {
      return;
    }
    if (ts_node_is_null(name)) return;
    add(SymbolKind::function, std::string(text(name)), qualify(scope, one_line(text(left))), signature(outer, right), assignment, std::nullopt, parent, outer);
  }
};

}  // namespace

void walk_script(std::string_view source, TSNode root, core::Structure& out) {
  Script script(source, out);
  script.statements(root, 0, -1, "");
  script.occurrences(root);
}

}  // namespace argus::lang

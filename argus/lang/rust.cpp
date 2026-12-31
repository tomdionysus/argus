//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// Rust: modules, types, traits, impl blocks and their methods, constants, statics, aliases and
// `macro_rules!`. Function bodies are not entered.

#include <string>
#include <string_view>

#include "argus/lang/parser.h"
#include "argus/lang/walk.h"

namespace argus::lang {

namespace {

using core::SymbolKind;

bool rust_identifier(std::string_view type, std::string_view, const char*) {
  return type == "identifier" || type == "type_identifier" || type == "field_identifier" || type == "shorthand_field_identifier";
}

bool rust_doc(std::string_view type, std::string_view) { return type == "line_comment" || type == "block_comment"; }

constexpr Climb kRustClimbs[] = {{"call_expression", "function", true},
                                 {"macro_invocation", "macro", true},
                                 {"field_expression", "field", false},
                                 {"scoped_identifier", "name", false},
                                 {"generic_function", "function", false}};

constexpr Access kRustAccesses[] = {{"field_expression", "field", "value", AccessKind::member},
                                    {"scoped_identifier", "name", "path", AccessKind::scope},
                                    {"scoped_type_identifier", "name", "path", AccessKind::scope},
                                    {"generic_function", "function", nullptr, AccessKind::wrap}};

const Grammar kRust{"::", rust_identifier, rust_doc, kRustClimbs, kRustAccesses, "self", "identifier", nullptr, nullptr, {}, {}, {}, nullptr, {}};

class Rust : public Walk {
 public:
  Rust(std::string_view source, core::Structure& out) : Walk(kRust, source, out) {}

  void items(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, bool in_type) {
    if (depth > max_nesting || ts_node_is_null(node)) return;
    const std::uint32_t count = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) item(ts_node_named_child(node, i), depth + 1, parent, scope, in_type);
  }

 private:
  void item(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, bool in_type) {
    const std::string_view type = type_of(node);
    // The attributes just above an item start its span; its doc comment is above them.
    TSNode top = node;
    for (TSNode prev = ts_node_prev_named_sibling(node); !ts_node_is_null(prev) && type_of(prev) == "attribute_item"; prev = ts_node_prev_named_sibling(prev)) {
      top = prev;
    }
    const TSNode name = field(node, "name");
    const TSNode body = field(node, "body");
    const std::string named = ts_node_is_null(name) ? std::string() : std::string(text(name));
    const std::string qualified = qualify(scope, named);
    const std::string whole = one_line(text(node));
    const std::string before_body = ts_node_is_null(body) ? whole : head(node, body);
    if (type == "use_declaration") {
      uses(field(node, "argument"), "", depth);
    } else if (type == "mod_item") {
      if (named.empty()) return;
      if (ts_node_is_null(body)) relate(core::RelationKind::include, named, -1, node);
      const std::int32_t self = add(SymbolKind::module, named, qualified, before_body, node, std::nullopt, parent, top);
      items(body, depth, self, qualified, false);
    } else if (type == "struct_item" || type == "union_item") {
      if (named.empty()) return;
      const bool fields = !ts_node_is_null(body) && type_of(body) == "field_declaration_list";
      const SymbolKind kind = type == "struct_item" ? SymbolKind::struct_ : SymbolKind::union_;
      const std::int32_t self = add(kind, named, qualified, fields ? before_body : whole, node, std::nullopt, parent, top);
      if (fields) members(body, "field_declaration", SymbolKind::field, self, qualified);
    } else if (type == "enum_item") {
      if (named.empty()) return;
      const std::int32_t self = add(SymbolKind::enum_, named, qualified, before_body, node, std::nullopt, parent, top);
      if (!ts_node_is_null(body)) members(body, "enum_variant", SymbolKind::constant, self, qualified);
    } else if (type == "trait_item") {
      if (named.empty()) return;
      const std::int32_t self = add(SymbolKind::trait, named, qualified, before_body, node, std::nullopt, parent, top);
      items(body, depth, self, qualified, true);
    } else if (type == "impl_item") {
      const std::string implemented = type_name(field(node, "type"));
      if (implemented.empty()) return;
      const std::string inner = qualify(scope, implemented);
      const std::int32_t self = add(SymbolKind::impl, implemented, inner, before_body, node, std::nullopt, parent, top);
      const TSNode trait = field(node, "trait");
      if (self >= 0 && !ts_node_is_null(trait)) relate(core::RelationKind::implements, without_arguments(trait), self, trait);
      items(body, depth, self, inner, true);
    } else if (type == "function_item" || type == "function_signature_item") {
      if (named.empty()) return;
      add(in_type ? SymbolKind::method : SymbolKind::function, named, qualified, before_body, node, std::nullopt, parent, top);
    } else if (type == "const_item" || type == "static_item") {
      if (named.empty()) return;
      add(type == "const_item" ? SymbolKind::constant : SymbolKind::variable, named, qualified, whole, node, std::nullopt, parent, top);
    } else if (type == "type_item") {
      if (named.empty()) return;
      add(SymbolKind::alias, named, qualified, whole, node, std::nullopt, parent, top);
    } else if (type == "macro_definition") {
      if (named.empty()) return;
      add(SymbolKind::macro, named, qualified, one_line("macro_rules! " + named), node, std::nullopt, parent, top);
    } else if (type == "foreign_mod_item") {
      items(body, depth, parent, scope, false);
    }
  }

  // Each path a `use` tree brings in, below `prefix`.
  void uses(TSNode node, const std::string& prefix, std::size_t depth) {
    if (depth > max_nesting || ts_node_is_null(node)) return;
    const std::string_view type = type_of(node);
    const auto join = [&](std::string path) { return prefix.empty() ? path : path.empty() ? prefix : prefix + "::" + path; };
    if (type == "use_as_clause") {
      uses(field(node, "path"), prefix, depth + 1);
    } else if (type == "scoped_use_list") {
      const TSNode path = field(node, "path");
      uses(field(node, "list"), ts_node_is_null(path) ? prefix : join(one_line(text(path))), depth + 1);
    } else if (type == "use_list") {
      for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) uses(ts_node_named_child(node, i), prefix, depth + 1);
    } else if (type == "use_wildcard") {
      std::string path = one_line(text(node));
      if (path.ends_with("*")) path.pop_back();
      if (path.ends_with("::")) path.resize(path.size() - 2);
      relate(core::RelationKind::import, join(path), -1, node);
    } else if (type == "self") {
      relate(core::RelationKind::import, prefix, -1, node);
    } else {
      relate(core::RelationKind::import, join(one_line(text(node))), -1, node);
    }
  }

  void members(TSNode body, std::string_view kind_of, SymbolKind kind, std::int32_t parent, const std::string& scope) {
    const std::uint32_t count = ts_node_named_child_count(body);
    for (std::uint32_t i = 0; i < count; ++i) {
      const TSNode member = ts_node_named_child(body, i);
      if (type_of(member) != kind_of) continue;
      const TSNode name = field(member, "name");
      if (ts_node_is_null(name)) continue;
      const std::string named(text(name));
      add(kind, named, qualify(scope, named), one_line(text(member)), member, std::nullopt, parent);
    }
  }

  // The plain name of an implemented type: `Session` for `Session<T>` or `net::Session`.
  std::string type_name(TSNode node) const {
    for (std::size_t i = 0; i < max_nesting && !ts_node_is_null(node); ++i) {
      const std::string_view type = type_of(node);
      if (type == "generic_type") {
        node = field(node, "type");
      } else if (type == "scoped_type_identifier") {
        node = field(node, "name");
      } else {
        return one_line(text(node));
      }
    }
    return {};
  }
};

}  // namespace

void walk_rust(std::string_view source, TSNode root, core::Structure& out) {
  Rust rust(source, out);
  rust.items(root, 0, -1, "", false);
  rust.occurrences(root);
}

}  // namespace argus::lang

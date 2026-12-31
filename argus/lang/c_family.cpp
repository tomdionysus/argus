//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "argus/lang/parser.h"
#include "argus/lang/types.h"
#include "argus/lang/walk.h"

namespace argus::lang {

namespace {

using core::SymbolKind;

bool is_specifier(std::string_view type) {
  return type == "class_specifier" || type == "struct_specifier" || type == "union_specifier" || type == "enum_specifier";
}

bool c_identifier(std::string_view type, std::string_view, const char*) {
  return type == "identifier" || type == "field_identifier" || type == "type_identifier" || type == "namespace_identifier";
}

bool c_doc(std::string_view type, std::string_view) { return type == "comment"; }

// A call where the name is what is called: `f(x)`, `o.f(x)`, `p->f(x)`, `N::f(x)`, `f<T>(x)`, and
// the member or base a constructor's initialiser constructs, `: _m(x)` or `: N::Base(x)`.
constexpr Climb kCClimbs[] = {{"call_expression", "function", true},
                              {"field_expression", "field", false},
                              {"qualified_identifier", "name", false},
                              {"template_function", "name", false},
                              {"field_initializer", nullptr, true}};

// How a name is reached: `o.f`, `p->f`, `N::f`, the name of `f<T>`, and `.f = 1` in an initialiser.
constexpr Access kCAccesses[] = {{"field_expression", "field", "argument", AccessKind::member}, {"qualified_identifier", "name", "scope", AccessKind::scope},
                                 {"template_function", "name", nullptr, AccessKind::wrap},      {"template_method", "name", nullptr, AccessKind::wrap},
                                 {"template_type", "name", nullptr, AccessKind::wrap},          {"field_designator", nullptr, nullptr, AccessKind::loose}};

TSNode inner_declarator(TSNode node) {
  const TSNode inner = field(node, "declarator");
  if (!ts_node_is_null(inner)) return inner;
  // A reference or parenthesized declarator names no field: its declarator is its last named child.
  const std::uint32_t count = ts_node_named_child_count(node);
  return count == 0 ? TSNode{} : ts_node_named_child(node, count - 1);
}

std::string_view text_of(TSNode node, std::string_view source) {
  const std::uint32_t begin = ts_node_start_byte(node);
  const std::uint32_t end = ts_node_end_byte(node);
  return begin > end || end > source.size() ? std::string_view() : source.substr(begin, end - begin);
}

// `T x(a, b)` in a body, which the grammar reads as a function declared: a variable built from the
// names, when each parameter is a bare name with no declarator. `T x()` declares a function.
bool built_from_names(TSNode declarator) {
  const TSNode parameters = field(declarator, "parameters");
  const std::uint32_t count = ts_node_is_null(parameters) ? 0 : ts_node_named_child_count(parameters);
  if (count == 0) return false;
  for (std::uint32_t i = 0; i < count; ++i) {
    const TSNode p = ts_node_named_child(parameters, i);
    if (type_of(p) != "parameter_declaration" || !ts_node_is_null(field(p, "declarator")) || type_of(field(p, "type")) != "type_identifier") return false;
  }
  return true;
}

// The locals a declaration in a body, a parameter or a range-for declares, each with its type as
// written and a `*` where its declarator points. A function declared, or a pointer to one, is none.
void c_declared(TSNode node, std::string_view source, std::vector<Local>& out) {
  const std::string_view type = type_of(node);
  if (type == "lambda_capture_initializer") {
    // `[x = e]`: x is what e is.
    const TSNode name = field(node, "left");
    if (!ts_node_is_null(name) && type_of(name) == "identifier" && out.size() < max_locals) {
      out.push_back(Local{std::string(text_of(name, source)), {}, field(node, "right"), false, {}});
    }
    return;
  }
  if (type != "declaration" && type != "parameter_declaration" && type != "optional_parameter_declaration" && type != "for_range_loop") return;
  const TSNode written = field(node, "type");
  if (ts_node_is_null(written)) return;
  std::string_view base = text_of(written, source);
  if (base.size() > max_via) base = {};
  // `auto x = e` is what e is; `for (auto& x : e)` an element of it.
  const bool deduced = type_of(written) == "placeholder_type_specifier";
  const std::uint32_t count = ts_node_child_count(node);
  for (std::uint32_t i = 0; i < count && out.size() < max_locals; ++i) {
    const char* const field_name = ts_node_field_name_for_child(node, i);
    if (field_name == nullptr || std::strcmp(field_name, "declarator") != 0) continue;
    TSNode declarator = ts_node_child(node, i);
    bool pointer = false;
    TSNode init = deduced && type == "for_range_loop" ? field(node, "right") : TSNode{};
    for (std::size_t depth = 0; depth < max_nesting && !ts_node_is_null(declarator); ++depth) {
      const std::string_view kind = type_of(declarator);
      if (kind == "init_declarator" && deduced && type == "declaration") init = field(declarator, "value");
      if (kind == "pointer_declarator") {
        pointer = true;
      } else if (kind == "function_declarator") {
        if (type != "declaration" || pointer || !built_from_names(declarator)) {
          declarator = TSNode{};
          break;
        }
      } else if (kind != "init_declarator" && kind != "reference_declarator" && kind != "array_declarator" && kind != "parenthesized_declarator" &&
                 kind != "attributed_declarator") {
        break;
      }
      declarator = inner_declarator(declarator);
    }
    if (ts_node_is_null(declarator)) continue;
    if (type_of(declarator) == "identifier") {
      std::string declared = base.empty() || deduced ? std::string() : std::string(base) + (pointer ? "*" : "");
      out.push_back(Local{std::string(text_of(declarator, source)), std::move(declared), init, type == "for_range_loop" && !ts_node_is_null(init), {}});
    } else if (type_of(declarator) == "structured_binding_declarator") {
      const std::uint32_t names = ts_node_named_child_count(declarator);
      for (std::uint32_t k = 0; k < names && out.size() < max_locals; ++k) {
        const TSNode name = ts_node_named_child(declarator, k);
        if (type_of(name) == "identifier") out.push_back(Local{std::string(text_of(name, source)), {}, {}, false, {}});
      }
    }
  }
}

std::string c_reach(std::string_view type, bool arrow) { return reached_type(core::Language::cpp, type, arrow); }

// The smart pointer `make_unique<T>(x)`, `std::make_shared<T>(x)` and their kin return.
std::string c_made(TSNode call, std::string_view source) {
  TSNode function = field(call, "function");
  if (!ts_node_is_null(function) && type_of(function) == "qualified_identifier") function = field(function, "name");
  if (ts_node_is_null(function) || type_of(function) != "template_function") return {};
  const std::string_view name = text_of(field(function, "name"), source);
  const std::string_view arguments = text_of(field(function, "arguments"), source);
  if (arguments.empty()) return {};
  if (name == "make_unique" || name == "make_unique_for_overwrite") return "std::unique_ptr" + std::string(arguments);
  if (name == "make_shared" || name == "make_shared_for_overwrite" || name == "allocate_shared") return "std::shared_ptr" + std::string(arguments);
  return {};
}

// tree-sitter reads these as names called; they are operators.
constexpr std::string_view kCOperators[] = {"static_cast", "dynamic_cast", "const_cast", "reinterpret_cast", "typeid"};

const Grammar kCFamily{"::",
                       c_identifier,
                       c_doc,
                       kCClimbs,
                       kCAccesses,
                       "this",
                       "identifier",
                       c_declared,
                       c_reach,
                       kCOperators,
                       {"call_expression", "function"},
                       {"subscript_expression", "argument"},
                       c_made,
                       "conditional_expression"};

// A walk of a C or C++ syntax tree, collecting definitions. Function bodies are not entered:
// what is defined inside one is not part of the file's map.
class CFamily : public Walk {
 public:
  CFamily(TSParser* parser, std::string_view source, std::string_view parsed, core::Structure& out)
      : Walk(kCFamily, source, out), _parser(parser), _parsed(parsed) {}

  void visit(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, bool in_type) {
    if (depth > max_nesting || ts_node_is_null(node)) return;
    const std::string_view type = type_of(node);
    if (type == "ERROR" && parent < 0 && recover(node, depth)) return;
    if (type == "translation_unit" || type == "declaration_list" || type == "field_declaration_list" || type == "linkage_specification" || type == "ERROR" ||
        type.starts_with("preproc_if") || type.starts_with("preproc_el") || type == "export_declaration") {
      children(node, depth, parent, scope, in_type, std::nullopt);
    } else if (type == "template_declaration") {
      children(node, depth, parent, scope, in_type, ts_node_start_point(node).row);
    } else {
      definition(node, depth, parent, scope, in_type, std::nullopt);
    }
  }

 private:
  // tree-sitter's recovery from a break at file scope can fold the definitions after it into the
  // error. Read what ends before the next line that starts in column 0, then parse again from that
  // line to the end of the error, as a file of its own. Each pass starts at least a line further
  // on, and all of them together read no more than the file again.
  bool recover(TSNode error, std::size_t depth) {
    const std::uint32_t begin = ts_node_start_byte(error);
    const std::uint32_t end = std::min<std::uint32_t>(ts_node_end_byte(error), static_cast<std::uint32_t>(_source.size()));
    std::uint32_t row = ts_node_start_point(error).row;
    std::uint32_t restart = 0;
    for (std::uint32_t i = begin; i + 1 < end; ++i) {
      if (_source[i] != '\n') continue;
      ++row;
      const unsigned char next = static_cast<unsigned char>(_source[i + 1]);
      if (std::isalpha(next) != 0 || next == '_' || next == '#') {
        restart = i + 1;
        break;
      }
    }
    if (restart == 0 || end - restart > _source.size() - _reparsed) return false;
    _reparsed += end - restart;
    const std::uint32_t count = ts_node_named_child_count(error);
    for (std::uint32_t i = 0; i < count; ++i) {
      const TSNode child = ts_node_named_child(error, i);
      if (ts_node_end_byte(child) <= restart) visit(child, depth + 1, -1, "", false);
    }
    const TSRange range{TSPoint{row, 0}, ts_node_end_point(error), restart, end};
    if (!ts_parser_set_included_ranges(_parser, &range, 1)) return true;
    TSTree* tree = ts_parser_parse_string(_parser, nullptr, _parsed.data(), static_cast<std::uint32_t>(_parsed.size()));
    ts_parser_set_included_ranges(_parser, nullptr, 0);
    if (tree == nullptr) return true;
    visit(ts_tree_root_node(tree), depth + 1, -1, "", false);
    ts_tree_delete(tree);
    return true;
  }

  void children(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, bool in_type, Row first_row) {
    const std::uint32_t count = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) {
      const TSNode child = ts_node_named_child(node, i);
      if (!in_type && i + 1 < count && macro_made(child, ts_node_named_child(node, i + 1), parent, scope)) {
        ++i;
      } else if (first_row) {
        definition(child, depth + 1, parent, scope, in_type, first_row);
      } else {
        visit(child, depth + 1, parent, scope, in_type);
      }
    }
  }

  void definition(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, bool in_type, Row first_row) {
    const std::string_view type = type_of(node);
    if (type == "namespace_definition") {
      const TSNode name = field(node, "name");
      const std::string named = ts_node_is_null(name) ? "(anonymous)" : std::string(text(name));
      const std::int32_t self = add(SymbolKind::namespace_, named, qualify(scope, named), "namespace " + named, node, first_row, parent);
      children(field(node, "body"), depth, self, qualify(scope, named), false, std::nullopt);
    } else if (is_specifier(type)) {
      specifier(node, node, depth, parent, scope, first_row);
    } else if (type == "function_definition") {
      function(node, depth, parent, scope, in_type, first_row);
    } else if (type == "declaration" || type == "field_declaration") {
      declaration(node, depth, parent, scope, in_type, first_row);
    } else if (type == "type_definition") {
      type_definition(node, depth, parent, scope, first_row);
    } else if (type == "alias_declaration" || type == "concept_definition") {
      const TSNode name = field(node, "name");
      if (ts_node_is_null(name)) return;
      const std::string named(text(name));
      add(type == "alias_declaration" ? SymbolKind::alias : SymbolKind::type, named, qualify(scope, named), one_line(text(node)), node, first_row, parent);
    } else if (type == "preproc_def" || type == "preproc_function_def") {
      const TSNode name = field(node, "name");
      if (ts_node_is_null(name)) return;
      std::string_view line = text(node);
      line = line.substr(0, line.find('\n'));
      if (line.ends_with('\\')) line.remove_suffix(1);
      const std::string named(text(name));
      add(SymbolKind::macro, named, named, one_line(line), node, first_row, parent);
    } else if (type == "preproc_include") {
      const TSNode path = field(node, "path");
      if (!ts_node_is_null(path)) relate(core::RelationKind::include, unquote(path), -1, node);
    } else if (type == "template_declaration" || type == "ERROR" || type == "linkage_specification") {
      visit(node, depth + 1, parent, scope, in_type);
    }
  }

  // Each base in a class's base clause, as written, without a trailing template argument list.
  void bases(TSNode node, std::int32_t self) {
    const std::uint32_t count = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) {
      const TSNode clause = ts_node_named_child(node, i);
      if (type_of(clause) != "base_class_clause") continue;
      const std::uint32_t n = ts_node_named_child_count(clause);
      for (std::uint32_t k = 0; k < n; ++k) {
        const TSNode base = ts_node_named_child(clause, k);
        const std::string_view kind = type_of(base);
        if (kind != "type_identifier" && kind != "qualified_identifier" && kind != "template_type") continue;
        relate(core::RelationKind::base, without_arguments(base), self, base);
      }
    }
  }

  // A class, struct, union or enum with a body. `outer` is the declaration it is the type of,
  // which gives its span and the start of its signature.
  void specifier(TSNode node, TSNode outer, std::size_t depth, std::int32_t parent, const std::string& scope, Row first_row) {
    const TSNode body = field(node, "body");
    if (ts_node_is_null(body)) return;
    const std::string_view type = type_of(node);
    const SymbolKind kind = type == "class_specifier"    ? SymbolKind::class_
                            : type == "struct_specifier" ? SymbolKind::struct_
                            : type == "union_specifier"  ? SymbolKind::union_
                                                         : SymbolKind::enum_;
    const TSNode name = field(node, "name");
    std::int32_t self = parent;
    std::string inner = scope;
    if (!ts_node_is_null(name)) {
      const std::string named(text(name));
      inner = qualify(scope, named);
      self = add(kind, named, inner, one_line(between(ts_node_start_byte(outer), ts_node_start_byte(body))), outer, first_row, parent);
      if (self >= 0) bases(node, self);
    }
    if (kind == SymbolKind::enum_) {
      const std::uint32_t count = ts_node_named_child_count(body);
      for (std::uint32_t i = 0; i < count; ++i) {
        const TSNode e = ts_node_named_child(body, i);
        if (type_of(e) != "enumerator") continue;
        const std::string named(text(field(e, "name")));
        add(SymbolKind::constant, named, qualify(inner, named), one_line(text(e)), e, std::nullopt, self);
      }
      return;
    }
    children(body, depth, self, inner, true, std::nullopt);
  }

  void function(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, bool in_type, Row first_row) {
    (void)depth;
    const TSNode declarator = function_declarator(field(node, "declarator"));
    if (ts_node_is_null(declarator)) return;
    std::string qualifier;
    std::string named = name_of(field(declarator, "declarator"), qualifier);
    if (named.empty()) return;
    std::string qualified = qualify(qualify(scope, qualifier), named);
    if (!in_type && qualifier.empty() && ts_node_is_null(field(node, "type")) && macro_like(named)) {
      // TEST(Suite, Name) { ... }: called by the whole call, found by its last argument.
      qualified = qualify(scope, one_line(text(declarator)));
      const TSNode parameters = field(declarator, "parameters");
      const std::uint32_t n = ts_node_is_null(parameters) ? 0 : ts_node_named_child_count(parameters);
      if (n > 0) {
        const std::string last = one_line(text(ts_node_named_child(parameters, n - 1)));
        if (!last.empty() && std::all_of(last.begin(), last.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }))
          named = last;
      }
    }
    // The signature ends before the body, or before the member initialisers when there are any.
    TSNode body = field(node, "body");
    const std::uint32_t count = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) {
      const TSNode child = ts_node_named_child(node, i);
      if (type_of(child) == "field_initializer_list") {
        body = child;
        break;
      }
    }
    const std::string signature = ts_node_is_null(body) ? one_line(text(node)) : one_line(between(ts_node_start_byte(node), ts_node_start_byte(body)));
    const SymbolKind kind = (in_type || !qualifier.empty()) ? SymbolKind::method : SymbolKind::function;
    add(kind, named, qualified, signature, node, first_row, parent);
  }

  void declaration(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, bool in_type, Row first_row) {
    const TSNode type = field(node, "type");
    if (!ts_node_is_null(type) && is_specifier(type_of(type))) specifier(type, node, depth, parent, scope, first_row);
    const bool constant = holds_qualifier(node, "const") || holds_qualifier(node, "constexpr");
    const std::uint32_t count = ts_node_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) {
      const char* field_name = ts_node_field_name_for_child(node, i);
      if (field_name == nullptr || std::strcmp(field_name, "declarator") != 0) continue;
      const TSNode declarator = ts_node_child(node, i);
      const TSNode function = function_declarator(declarator);
      std::string qualifier;
      if (!ts_node_is_null(function)) {
        const std::string named = name_of(field(function, "declarator"), qualifier);
        if (named.empty()) continue;
        const SymbolKind kind = (in_type || !qualifier.empty()) ? SymbolKind::method : SymbolKind::function;
        add(kind, named, qualify(qualify(scope, qualifier), named), one_line(text(node)), node, first_row, parent);
        continue;
      }
      const std::string named = name_of(innermost(declarator), qualifier);
      if (named.empty()) continue;
      const SymbolKind kind = in_type ? SymbolKind::field : constant ? SymbolKind::constant : SymbolKind::variable;
      add(kind, named, qualify(qualify(scope, qualifier), named), one_line(text(node)), node, first_row, parent);
    }
  }

  void type_definition(TSNode node, std::size_t depth, std::int32_t parent, const std::string& scope, Row first_row) {
    const TSNode type = field(node, "type");
    std::string signature = one_line(text(node));
    if (!ts_node_is_null(type) && is_specifier(type_of(type))) {
      specifier(type, node, depth, parent, scope, first_row);
      const TSNode body = field(type, "body");
      if (!ts_node_is_null(body)) {
        signature = one_line(std::string(between(ts_node_start_byte(node), ts_node_start_byte(body))) + "{...}" +
                             std::string(between(ts_node_end_byte(body), ts_node_end_byte(node))));
      }
    }
    const std::uint32_t count = ts_node_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) {
      const char* field_name = ts_node_field_name_for_child(node, i);
      if (field_name == nullptr || std::strcmp(field_name, "declarator") != 0) continue;
      std::string qualifier;
      const std::string named = name_of(innermost(ts_node_child(node, i)), qualifier);
      if (!named.empty()) add(SymbolKind::type, named, qualify(scope, named), signature, node, first_row, parent);
    }
  }

  // The function declarator under pointers, references and parentheses, or a null node.
  static TSNode function_declarator(TSNode node) {
    for (std::size_t i = 0; i < max_nesting && !ts_node_is_null(node); ++i) {
      const std::string_view type = type_of(node);
      if (type == "function_declarator") return node;
      if (type != "pointer_declarator" && type != "reference_declarator" && type != "parenthesized_declarator" && type != "attributed_declarator") break;
      node = inner_declarator(node);
    }
    return TSNode{};
  }

  // The name under every declarator wrapper: init, pointer, reference, array, function.
  static TSNode innermost(TSNode node) {
    for (std::size_t i = 0; i < max_nesting && !ts_node_is_null(node); ++i) {
      const std::string_view type = type_of(node);
      if (type != "init_declarator" && type != "pointer_declarator" && type != "reference_declarator" && type != "array_declarator" &&
          type != "parenthesized_declarator" && type != "attributed_declarator" && type != "function_declarator") {
        return node;
      }
      node = inner_declarator(node);
    }
    return TSNode{};
  }

  // The plain name of a declarator's name node, with what qualifies it (`net::Session`) apart.
  std::string name_of(TSNode node, std::string& qualifier) {
    for (std::size_t i = 0; i < max_nesting && !ts_node_is_null(node); ++i) {
      const std::string_view type = type_of(node);
      if (type == "qualified_identifier") {
        const TSNode scope = field(node, "scope");
        if (!ts_node_is_null(scope)) qualifier = qualify(qualifier, std::string(text(scope)));
        node = field(node, "name");
      } else if (type == "template_function" || type == "template_method") {
        node = field(node, "name");
      } else if (type == "identifier" || type == "field_identifier" || type == "type_identifier" || type == "destructor_name" || type == "operator_name" ||
                 type == "operator_cast") {
        return one_line(text(node));
      } else {
        return {};
      }
    }
    return {};
  }

  bool holds_qualifier(TSNode node, std::string_view word) {
    const std::uint32_t count = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) {
      const TSNode child = ts_node_named_child(node, i);
      if (type_of(child) == "type_qualifier" && text(child) == word) return true;
    }
    return false;
  }

  // `NAME("suite", name) { ... }`: a macro's call with a string, which tree-sitter reads as a
  // statement and then a block, is one definition, as `TEST(Suite, Name)` is. It is named by its
  // last plain argument, or else its first string; its body is not entered.
  bool macro_made(TSNode statement, TSNode body, std::int32_t parent, const std::string& scope) {
    if (type_of(statement) != "expression_statement" || type_of(body) != "compound_statement" || ts_node_named_child_count(statement) != 1) return false;
    const TSNode call = ts_node_named_child(statement, 0);
    if (type_of(call) != "call_expression") return false;
    const TSNode function = field(call, "function");
    if (ts_node_is_null(function) || type_of(function) != "identifier" || !macro_like(text(function))) return false;
    const TSNode arguments = field(call, "arguments");
    const std::uint32_t n = ts_node_is_null(arguments) ? 0 : ts_node_named_child_count(arguments);
    std::string named;
    for (std::uint32_t k = 0; k < n; ++k) {
      const TSNode argument = ts_node_named_child(arguments, k);
      if (type_of(argument) == "identifier") {
        named = text(argument);
      } else if (type_of(argument) == "string_literal" && named.empty() && ts_node_named_child_count(argument) == 1) {
        named = text(ts_node_named_child(argument, 0));
      } else if (type_of(argument) != "string_literal") {
        return false;
      }
    }
    if (named.empty()) return false;
    const std::string written = one_line(text(call));
    Walk::add(SymbolKind::function, named, qualify(scope, written), written, body, ts_node_start_point(statement).row, parent, statement);
    return true;
  }

  // A name only a macro would have: capitals, digits and underscores.
  static bool macro_like(std::string_view name) {
    return std::any_of(name.begin(), name.end(), [](char c) { return c >= 'A' && c <= 'Z'; }) &&
           std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; });
  }

  // A templated definition starts, and has its doc comment above, its outermost `template`.
  std::int32_t add(SymbolKind kind, const std::string& name, const std::string& qualified, std::string signature, TSNode node, Row first_row,
                   std::int32_t parent) {
    TSNode top = node;
    if (first_row) {
      for (TSNode up = ts_node_parent(node); !ts_node_is_null(up) && type_of(up) == "template_declaration"; up = ts_node_parent(up)) top = up;
    }
    return Walk::add(kind, name, qualified, std::move(signature), node, first_row, parent, top);
  }

  TSParser* _parser;
  std::string_view _parsed;   // what the parser reads: the source, its annotation macros blanked
  std::size_t _reparsed = 0;  // bytes parsed again in recovery
};

}  // namespace

void walk_c_family(TSParser* parser, std::string_view source, std::string_view parsed, TSNode root, core::Structure& out) {
  CFamily family(parser, source, parsed, out);
  family.visit(root, 0, -1, "", false);
  family.occurrences(root);
}

namespace {

// A token of C or C++ as the blanking needs it: an identifier, or one character of punctuation.
struct Token {
  std::uint32_t begin = 0;
  std::uint32_t end = 0;
  bool identifier = false;
};

bool upper_name(std::string_view word) {
  if (word.size() < 2) return false;
  bool letter = false;
  for (const char c : word) {
    if (c >= 'A' && c <= 'Z') {
      letter = true;
    } else if (c != '_' && (c < '0' || c > '9')) {
      return false;
    }
  }
  return letter;
}

// The identifiers and punctuation of `source`, past comments, literals and preprocessor lines.
std::vector<Token> c_tokens(std::string_view source) {
  std::vector<Token> out;
  const std::size_t n = source.size();
  bool line_start = true;
  std::size_t i = 0;
  while (i < n) {
    const char c = source[i];
    if (c == '\n') {
      line_start = true;
      ++i;
    } else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
      ++i;
    } else if (c == '#' && line_start) {
      while (i < n && source[i] != '\n') i += source[i] == '\\' && i + 1 < n ? 2 : 1;
    } else if (c == '/' && i + 1 < n && source[i + 1] == '/') {
      while (i < n && source[i] != '\n') ++i;
    } else if (c == '/' && i + 1 < n && source[i + 1] == '*') {
      const std::size_t close = source.find("*/", i + 2);
      i = close == std::string_view::npos ? n : close + 2;
    } else if (c == '"' || c == '\'') {
      line_start = false;
      std::size_t j = i + 1;
      if (c == '"' && i > 0 && source[i - 1] == 'R') {
        const std::size_t paren = source.find('(', j);
        const std::string close = ")" + std::string(source.substr(j, paren == std::string_view::npos ? 0 : paren - j)) + "\"";
        const std::size_t end = paren == std::string_view::npos ? std::string_view::npos : source.find(close, paren);
        i = end == std::string_view::npos ? n : end + close.size();
        continue;
      }
      while (j < n && source[j] != c && source[j] != '\n') j += source[j] == '\\' ? 2 : 1;
      i = std::min(n, j + 1);
    } else if (std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_') {
      line_start = false;
      std::size_t j = i;
      while (j < n && (std::isalnum(static_cast<unsigned char>(source[j])) != 0 || source[j] == '_')) ++j;
      out.push_back({static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(j), true});
      i = j;
    } else if (std::isdigit(static_cast<unsigned char>(c)) != 0) {
      line_start = false;
      while (i < n && (std::isalnum(static_cast<unsigned char>(source[i])) != 0 || source[i] == '.' || source[i] == '\'')) ++i;
    } else {
      line_start = false;
      out.push_back({static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(i + 1), false});
      ++i;
    }
  }
  return out;
}

bool any_of(std::string_view word, std::initializer_list<std::string_view> words) { return std::find(words.begin(), words.end(), word) != words.end(); }

}  // namespace

std::string blank_annotation_macros(std::string_view source) {
  if (source.size() > std::numeric_limits<std::uint32_t>::max()) return {};
  const std::vector<Token> tokens = c_tokens(source);
  const auto word = [&](std::size_t k) { return k < tokens.size() ? source.substr(tokens[k].begin, tokens[k].end - tokens[k].begin) : std::string_view(); };
  const auto is = [&](std::size_t k, char p) { return k < tokens.size() && !tokens[k].identifier && source[tokens[k].begin] == p; };
  // Where each `(` closes, and which `(` each `)` opens.
  std::vector<std::size_t> match(tokens.size(), tokens.size());
  std::vector<std::size_t> open;
  for (std::size_t k = 0; k < tokens.size(); ++k) {
    if (is(k, '(')) {
      open.push_back(k);
    } else if (is(k, ')') && !open.empty()) {
      match[k] = open.back();
      match[open.back()] = k;
      open.pop_back();
    }
  }
  std::string out;
  const auto blanked_at = [&](std::size_t k) { return !out.empty() && out[tokens[k].begin] == ' '; };
  // What may stand before a macro that annotates a declarator, and what may follow it; after another
  // call-shaped macro only if that one was blanked, so `A(x) B(y);` in a body is left alone.
  const auto declarator_end = [&](std::size_t k) {
    if (is(k, ']')) return true;
    if (is(k, ')')) {
      const std::size_t o = match[k];
      if (o >= tokens.size() || o == 0) return false;
      const std::size_t before = o - 1;
      if (tokens[before].identifier) {
        if (upper_name(word(before))) return blanked_at(before);
        return !any_of(word(before), {"if", "while", "for", "switch", "catch", "return", "sizeof", "alignof", "decltype", "typeid", "static_assert", "alignas",
                                      "__attribute__", "__declspec", "defined"});
      }
      return is(before, '>') || is(before, ')') || is(before, ']');  // a template's, a call operator's, a lambda's
    }
    if (!tokens[k].identifier) return false;
    const std::string_view w = word(k);
    if (any_of(w, {"const", "volatile", "override", "final", "noexcept", "mutable"})) return true;
    return !any_of(w,
                   {"return",    "throw",        "case",      "else",    "do",       "goto",     "new",     "delete",   "co_return", "co_yield",  "co_await",
                    "sizeof",    "operator",     "using",     "typedef", "template", "typename", "class",   "struct",   "union",     "enum",      "namespace",
                    "public",    "private",      "protected", "static",  "inline",   "extern",   "virtual", "explicit", "friend",    "constexpr", "consteval",
                    "constinit", "thread_local", "register",  "mutable", "auto",     "void",     "int",     "char",     "bool",      "long",      "short",
                    "unsigned",  "signed",       "float",     "double",  "export",   "import",   "module",  "requires", "concept"});
  };
  const auto declaration_goes_on = [&](std::size_t k) {
    if (k >= tokens.size()) return false;
    if (is(k, ';') || is(k, '=') || is(k, '{') || is(k, ',') || is(k, ':') || (is(k, '-') && is(k + 1, '>'))) return true;
    if (!tokens[k].identifier) return false;
    const std::string_view w = word(k);
    return any_of(w, {"const", "override", "final", "noexcept", "mutable", "try"}) || (upper_name(w) && is(k + 1, '('));
  };
  const auto blank = [&](std::uint32_t begin, std::uint32_t end) {
    if (out.empty()) out.assign(source);
    for (std::uint32_t b = begin; b < end; ++b) {
      if (out[b] != '\n') out[b] = ' ';
    }
  };
  for (std::size_t k = 1; k < tokens.size(); ++k) {
    if (!tokens[k].identifier || !upper_name(word(k))) continue;
    if (any_of(word(k - 1), {"class", "struct", "union"}) && tokens[k - 1].identifier && k + 1 < tokens.size() && tokens[k + 1].identifier) {
      blank(tokens[k].begin, tokens[k].end);
    } else if (is(k + 1, '(') && match[k + 1] < tokens.size() && declarator_end(k - 1) && declaration_goes_on(match[k + 1] + 1)) {
      blank(tokens[k].begin, tokens[match[k + 1]].end);
    }
  }
  return out;
}

}  // namespace argus::lang

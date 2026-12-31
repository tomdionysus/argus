//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// Shell, every kind read with the Bash grammar: functions, aliases, and variables assigned or
// declared at the top level. Every command a script runs is a call.

#include <cstring>
#include <string>
#include <string_view>

#include "argus/lang/parser.h"
#include "argus/lang/walk.h"

namespace argus::lang {

namespace {

using core::SymbolKind;

bool shell_identifier(std::string_view type, std::string_view parent_type, const char* field_name) {
  if (type == "variable_name") return true;
  if (type != "word") return false;
  return parent_type == "command_name" || (parent_type == "function_definition" && field_name != nullptr && std::strcmp(field_name, "name") == 0);
}

bool shell_doc(std::string_view type, std::string_view text) { return type == "comment" && !text.starts_with("#!"); }

constexpr Climb kShellClimbs[] = {{"command_name", nullptr, false}, {"command", "name", true}};

const Grammar kShell{"", shell_identifier, shell_doc, kShellClimbs, {}, "", "", nullptr, nullptr, {}, {}, {}, nullptr, {}};

class Shell : public Walk {
 public:
  Shell(std::string_view source, core::Structure& out) : Walk(kShell, source, out) {}

  void program(TSNode root) {
    const std::uint32_t count = ts_node_named_child_count(root);
    for (std::uint32_t i = 0; i < count; ++i) statement(ts_node_named_child(root, i));
  }

  // Every `source` and `.` in the file, wherever it runs.
  void sources(TSNode node, std::size_t depth) {
    if (depth > max_nesting || ts_node_is_null(node)) return;
    if (type_of(node) == "command") {
      const TSNode name = field(node, "name");
      const std::string_view command = ts_node_is_null(name) ? std::string_view() : text(name);
      if (command == "source" || command == ".") {
        for (std::uint32_t i = 0; i < ts_node_child_count(node); ++i) {
          const char* field_name = ts_node_field_name_for_child(node, i);
          if (field_name == nullptr || std::strcmp(field_name, "argument") != 0) continue;
          const TSNode argument = ts_node_child(node, i);
          std::string path = unquote(argument);
          if (path.empty()) path = one_line(text(argument));
          relate(core::RelationKind::include, std::move(path), -1, node);
          break;
        }
      }
    }
    for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) sources(ts_node_named_child(node, i), depth + 1);
  }

 private:
  void statement(TSNode node) {
    const std::string_view type = type_of(node);
    const std::string signature = one_line(first_line(text(node)));
    if (type == "function_definition") {
      const TSNode name = field(node, "name");
      const TSNode body = field(node, "body");
      if (ts_node_is_null(name)) return;
      const std::string named(text(name));
      add(SymbolKind::function, named, named, ts_node_is_null(body) ? signature : head(node, body), node, std::nullopt, -1);
    } else if (type == "variable_assignment") {
      assignment(node, node, SymbolKind::variable, signature);
    } else if (type == "variable_assignments") {
      const std::uint32_t count = ts_node_named_child_count(node);
      for (std::uint32_t i = 0; i < count; ++i) assignment(ts_node_named_child(node, i), node, SymbolKind::variable, signature);
    } else if (type == "declaration_command") {
      const bool constant = ts_node_child_count(node) > 0 && text(ts_node_child(node, 0)) == "readonly";
      const std::uint32_t count = ts_node_named_child_count(node);
      for (std::uint32_t i = 0; i < count; ++i)
        assignment(ts_node_named_child(node, i), node, constant ? SymbolKind::constant : SymbolKind::variable, signature);
    } else if (type == "command") {
      const TSNode name = field(node, "name");
      if (ts_node_is_null(name) || text(name) != "alias") return;
      const std::uint32_t count = ts_node_child_count(node);
      for (std::uint32_t i = 0; i < count; ++i) {
        const char* field_name = ts_node_field_name_for_child(node, i);
        if (field_name == nullptr || std::strcmp(field_name, "argument") != 0) continue;
        const std::string_view argument = text(ts_node_child(node, i));
        const std::size_t equals = argument.find('=');
        if (equals == std::string_view::npos || equals == 0) continue;
        const std::string named(argument.substr(0, equals));
        add(SymbolKind::alias, named, named, signature, node, std::nullopt, -1);
      }
    }
  }

  void assignment(TSNode node, TSNode statement, SymbolKind kind, const std::string& signature) {
    if (type_of(node) != "variable_assignment") return;
    const TSNode name = field(node, "name");
    if (ts_node_is_null(name)) return;
    const std::string named(text(name));
    add(kind, named, named, signature, statement, std::nullopt, -1);
  }
};

}  // namespace

void walk_shell(std::string_view source, TSNode root, core::Structure& out) {
  Shell shell(source, out);
  shell.program(root);
  shell.sources(root, 0);
  shell.occurrences(root);
}

}  // namespace argus::lang

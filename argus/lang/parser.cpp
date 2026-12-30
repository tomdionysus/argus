//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/lang/parser.h"

#include <tree_sitter/api.h>

#include <cstdint>
#include <cstdlib>
#include <limits>

#include "argus/lang/outline.h"
#include "argus/lang/walk.h"

extern "C" {
const TSLanguage* tree_sitter_c();
const TSLanguage* tree_sitter_cpp();
const TSLanguage* tree_sitter_javascript();
const TSLanguage* tree_sitter_typescript();
const TSLanguage* tree_sitter_tsx();
const TSLanguage* tree_sitter_rust();
const TSLanguage* tree_sitter_python();
const TSLanguage* tree_sitter_bash();
}

namespace argus::lang {

Parser::Parser() : _parser(ts_parser_new()) {}

Parser::~Parser() { ts_parser_delete(_parser); }

core::Structure Parser::parse(core::Language language, std::string_view source) {
  core::Structure out;
  const TSLanguage* grammar = nullptr;
  void (*walk)(std::string_view, TSNode, core::Structure&) = nullptr;
  switch (language) {
    case core::Language::c:
      grammar = tree_sitter_c();
      break;
    case core::Language::cpp:
      grammar = tree_sitter_cpp();
      break;
    case core::Language::javascript:
      grammar = tree_sitter_javascript();
      walk = walk_script;
      break;
    case core::Language::typescript:
      grammar = tree_sitter_typescript();
      walk = walk_script;
      break;
    case core::Language::tsx:
      grammar = tree_sitter_tsx();
      walk = walk_script;
      break;
    case core::Language::rust:
      grammar = tree_sitter_rust();
      walk = walk_rust;
      break;
    case core::Language::python:
      grammar = tree_sitter_python();
      walk = walk_python;
      break;
    case core::Language::shell:
      grammar = tree_sitter_bash();
      walk = walk_shell;
      break;
    case core::Language::markdown:
      return markdown_outline(source);
    case core::Language::cmake:
      return cmake_outline(source);
    default:
      return out;
  }
  if (source.empty() || source.size() > std::numeric_limits<std::uint32_t>::max() || !ts_parser_set_language(_parser, grammar)) return out;
  const std::string blanked = walk == nullptr ? blank_annotation_macros(source) : std::string();
  const std::string_view parsed = blanked.empty() ? source : std::string_view(blanked);
  TSTree* tree = ts_parser_parse_string(_parser, nullptr, parsed.data(), static_cast<std::uint32_t>(parsed.size()));
  if (tree == nullptr) return out;
  if (walk != nullptr) {
    walk(source, ts_tree_root_node(tree), out);
  } else {
    walk_c_family(_parser, source, parsed, ts_tree_root_node(tree), out);
  }
  ts_tree_delete(tree);
  return out;
}

unsigned long long probe_structure(Parser& parser, std::string_view bytes) {
  using core::Language;
  std::uint32_t lines = 0;
  for (const char c : bytes) lines += c == '\n';
  lines += !bytes.empty() && bytes.back() != '\n';
  unsigned long long seen = 0;
  for (const Language language :
       {Language::c, Language::cpp, Language::javascript, Language::typescript, Language::tsx, Language::rust, Language::python, Language::shell}) {
    const core::Structure s = parser.parse(language, bytes);
    for (std::size_t k = 0; k < s.symbols.size(); ++k) {
      const core::Symbol& symbol = s.symbols[k];
      if (symbol.span.first_line < 1 || symbol.span.first_line > symbol.span.last_line || symbol.span.last_line > lines) std::abort();
      if (symbol.signature.size() > 4 * max_signature + 3) std::abort();  // a stray byte shows as \xNN
      if (symbol.parent >= 0) {
        if (static_cast<std::size_t>(symbol.parent) >= k) std::abort();
        const core::Span outer = s.symbols[static_cast<std::size_t>(symbol.parent)].span;
        if (symbol.span.first_line < outer.first_line || symbol.span.first_line > outer.last_line) std::abort();
      }
    }
    for (const core::Occurrence& o : s.occurrences) {
      if (o.line < 1 || o.line > lines || o.name.empty()) std::abort();
      if (o.enclosing >= 0) {
        if (static_cast<std::size_t>(o.enclosing) >= s.symbols.size()) std::abort();
        const core::Span span = s.symbols[static_cast<std::size_t>(o.enclosing)].span;
        if (o.line < span.first_line || o.line > span.last_line) std::abort();
      }
    }
    for (const core::Relation& r : s.relations) {
      if (r.line < 1 || r.line > lines || r.target.empty() || r.from < -1) std::abort();
      if (r.from >= 0) {
        if (static_cast<std::size_t>(r.from) >= s.symbols.size()) std::abort();
        const core::Span span = s.symbols[static_cast<std::size_t>(r.from)].span;
        if (r.line < span.first_line || r.line > span.last_line) std::abort();
      }
    }
    seen += s.symbols.size() + s.occurrences.size() + s.relations.size();
  }
  return seen;
}

}  // namespace argus::lang

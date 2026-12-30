//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/core/model.h"

#include <array>

namespace argus::core {

namespace {

constexpr std::array<std::string_view, 12> kLanguages = {"none", "c",      "cpp",   "javascript", "typescript", "tsx",
                                                         "rust", "python", "shell", "markdown",   "cmake",      "yaml"};
constexpr std::array<std::string_view, 19> kKinds = {"function",  "method", "class", "struct",   "union",    "enum",  "interface", "trait",  "impl", "type",
                                                     "namespace", "module", "macro", "variable", "constant", "field", "heading",   "target", "alias"};

}  // namespace

std::string_view file_kind_name(FileKind kind) {
  static constexpr std::array<std::string_view, 5> names = {"text", "structured", "binary", "too large", "deleted"};
  return names.at(static_cast<std::size_t>(kind));
}

std::string_view language_name(Language language) { return kLanguages.at(static_cast<std::size_t>(language)); }

Language language_from_name(std::string_view name) {
  if (name == "c++" || name == "cxx") return Language::cpp;
  if (name == "js" || name == "jsx") return Language::javascript;
  if (name == "ts") return Language::typescript;
  if (name == "py") return Language::python;
  if (name == "rs") return Language::rust;
  if (name == "sh" || name == "bash" || name == "zsh") return Language::shell;
  if (name == "md") return Language::markdown;
  for (std::size_t i = 0; i < kLanguages.size(); ++i) {
    if (kLanguages[i] == name) return static_cast<Language>(i);
  }
  return Language::none;
}

std::string_view symbol_kind_name(SymbolKind kind) { return kKinds.at(static_cast<std::size_t>(kind)); }

bool symbol_kind_from_name(std::string_view name, SymbolKind& out) {
  for (std::size_t i = 0; i < kKinds.size(); ++i) {
    if (kKinds[i] == name) {
      out = static_cast<SymbolKind>(i);
      return true;
    }
  }
  return false;
}

bool is_scope(SymbolKind kind) {
  switch (kind) {
    case SymbolKind::class_:
    case SymbolKind::struct_:
    case SymbolKind::union_:
    case SymbolKind::enum_:
    case SymbolKind::interface:
    case SymbolKind::trait:
    case SymbolKind::impl:
    case SymbolKind::namespace_:
    case SymbolKind::module:
      return true;
    default:
      return false;
  }
}

}  // namespace argus::core

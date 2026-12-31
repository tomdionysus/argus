//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/lang/types.h"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace argus::lang {

namespace {

constexpr std::size_t max_type_text = 512;
constexpr std::size_t max_depth = 8;

bool word_start(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool word_char(char c) { return word_start(c) || (c >= '0' && c <= '9'); }

// Words and single marks, `::` as one.
std::vector<std::string_view> tokens(std::string_view text) {
  std::vector<std::string_view> out;
  for (std::size_t i = 0; i < text.size();) {
    const char c = text[i];
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      ++i;
    } else if (word_start(c)) {
      std::size_t end = i + 1;
      while (end < text.size() && word_char(text[end])) ++end;
      out.push_back(text.substr(i, end - i));
      i = end;
    } else if (c == ':' && i + 1 < text.size() && text[i + 1] == ':') {
      out.push_back(text.substr(i, 2));
      i += 2;
    } else {
      out.push_back(text.substr(i, 1));
      ++i;
    }
  }
  return out;
}

bool is_word(std::string_view token) { return !token.empty() && word_start(token[0]); }

// Words that say how a thing is stored or which kind of type follows, not which type.
bool is_specifier(std::string_view word) {
  constexpr std::array<std::string_view, 19> specifiers = {"const",    "volatile", "static", "mutable", "constexpr",   "constinit", "inline",
                                                           "extern",   "struct",   "class",  "union",   "enum",        "typename",  "register",
                                                           "unsigned", "signed",   "friend", "virtual", "thread_local"};
  for (const std::string_view s : specifiers) {
    if (word == s) return true;
  }
  return false;
}

std::string reached(std::string_view declared, bool arrow, std::size_t depth) {
  if (declared.size() > max_type_text || depth > max_depth) return {};
  const std::vector<std::string_view> t = tokens(declared);
  std::size_t i = 0;
  bool sign = false;
  for (; i < t.size() && is_specifier(t[i]); ++i) sign = sign || t[i] == "unsigned" || t[i] == "signed";
  if (i == t.size()) return sign && !arrow ? "int" : "";
  if (t[i] == "::") ++i;
  if (i == t.size() || !is_word(t[i]) || t[i] == "auto" || t[i] == "decltype") return {};
  std::string path(t[i++]);
  while (i + 1 < t.size() && t[i] == "::" && is_word(t[i + 1])) {
    path += "::";
    path += t[i + 1];
    i += 2;
  }
  // The template arguments, when they follow: from the text after `<` to its `>`.
  std::string_view first_argument;
  bool arguments = false;
  if (i < t.size() && t[i] == "<") {
    arguments = true;
    const char* const begin = t[i].data() + 1;
    const char* cut = nullptr;
    std::size_t open = 0;
    for (; i < t.size(); ++i) {
      if (t[i] == "<" || t[i] == "(" || t[i] == "[") {
        ++open;
      } else if (t[i] == ">" || t[i] == ")" || t[i] == "]") {
        if (--open == 0) break;
      } else if (t[i] == "," && open == 1 && cut == nullptr) {
        cut = t[i].data();
      }
    }
    if (i == t.size()) return {};  // never closed
    if (cut == nullptr) cut = t[i].data();
    first_argument = std::string_view(begin, static_cast<std::size_t>(cut - begin));
    ++i;
    if (i < t.size() && t[i] == "::") return {};  // a name nested in the instance: the text does not say what it is
  }
  bool pointer = false;
  for (; i < t.size(); ++i) pointer = pointer || t[i] == "*";
  if (!arrow || pointer) return path;
  return arguments ? reached(first_argument, false, depth + 1) : std::string();
}

bool c_family(core::Language language) { return language == core::Language::c || language == core::Language::cpp; }

}  // namespace

std::string reached_type(core::Language language, std::string_view declared, bool arrow) {
  if (!c_family(language)) return {};
  return reached(declared, arrow, 0);
}

std::string element_type(core::Language language, std::string_view declared) {
  if (!c_family(language) || declared.size() > max_type_text) return {};
  const std::vector<std::string_view> t = tokens(declared);
  std::size_t i = 0;
  while (i < t.size() && is_specifier(t[i])) ++i;
  std::string_view last;
  for (; i < t.size() && (is_word(t[i]) || t[i] == "::"); ++i) {
    if (is_word(t[i])) last = t[i];
  }
  if (i < t.size() && t[i] == "<") {
    if (last.ends_with("map")) return {};
    const char* const begin = t[i].data() + 1;
    std::size_t open = 0;
    for (; i < t.size(); ++i) {
      if (t[i] == "<" || t[i] == "(" || t[i] == "[") {
        ++open;
      } else if (t[i] == ">" || t[i] == ")" || t[i] == "]") {
        if (--open == 0) break;
      } else if (t[i] == "," && open == 1) {
        break;
      }
      if (open == 0) return {};
    }
    if (i == t.size()) return {};
    std::string_view argument(begin, static_cast<std::size_t>(t[i].data() - begin));
    while (!argument.empty() && (argument.front() == ' ' || argument.front() == '\t')) argument.remove_prefix(1);
    while (!argument.empty() && (argument.back() == ' ' || argument.back() == '\t')) argument.remove_suffix(1);
    return std::string(argument);
  }
  // A pointer: the type before its last `*`.
  const std::size_t star = declared.rfind('*');
  if (star == std::string_view::npos) return {};
  std::string_view pointee = declared.substr(0, star);
  while (!pointee.empty() && (pointee.back() == ' ' || pointee.back() == '\t')) pointee.remove_suffix(1);
  return std::string(pointee);
}

std::string declared_type(core::Language language, std::string_view signature, std::string_view name) {
  if (!c_family(language) || name.empty() || signature.size() > max_type_text) return {};
  std::size_t open = 0;
  const std::vector<std::string_view> t = tokens(signature);
  for (std::size_t i = 0; i < t.size(); ++i) {
    if (t[i] == "<" || t[i] == "(") {
      ++open;
    } else if ((t[i] == ">" || t[i] == ")") && open > 0) {
      --open;
    } else if (open == 0 && (t[i] == "=" || t[i] == "{")) {
      break;  // past the declarator
    } else if (open == 0 && i > 0 && t[i] == name && t[i - 1] != "::") {
      std::string_view before = signature.substr(0, static_cast<std::size_t>(t[i].data() - signature.data()));
      while (!before.empty() && (before.back() == ' ' || before.back() == '\t')) before.remove_suffix(1);
      return std::string(before);
    }
  }
  return {};
}

}  // namespace argus::lang

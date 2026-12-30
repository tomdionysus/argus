//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/core/classify.h"

#include <algorithm>
#include <array>
#include <utility>

#include "argus/core/text.h"

namespace argus::core {

namespace {

std::string_view base_name(std::string_view path) {
  const auto slash = path.rfind('/');
  return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string_view extension(std::string_view name) {
  const auto dot = name.rfind('.');
  if (dot == std::string_view::npos || dot == 0) return {};
  return name.substr(dot + 1);
}

constexpr std::array<std::pair<std::string_view, Language>, 33> kExtensions = {{
    {"c", Language::c},
    {"cc", Language::cpp},
    {"cpp", Language::cpp},
    {"cxx", Language::cpp},
    {"c++", Language::cpp},
    {"hpp", Language::cpp},
    {"hh", Language::cpp},
    {"hxx", Language::cpp},
    {"h++", Language::cpp},
    {"ipp", Language::cpp},
    {"tpp", Language::cpp},
    {"inl", Language::cpp},
    {"js", Language::javascript},
    {"mjs", Language::javascript},
    {"cjs", Language::javascript},
    {"jsx", Language::javascript},
    {"ts", Language::typescript},
    {"mts", Language::typescript},
    {"cts", Language::typescript},
    {"tsx", Language::tsx},
    {"rs", Language::rust},
    {"py", Language::python},
    {"pyi", Language::python},
    {"sh", Language::shell},
    {"bash", Language::shell},
    {"zsh", Language::shell},
    {"ksh", Language::shell},
    {"dash", Language::shell},
    {"md", Language::markdown},
    {"markdown", Language::markdown},
    {"cmake", Language::cmake},
    {"bats", Language::shell},
    {"command", Language::shell},
}};

constexpr std::array<std::string_view, 12> kShellNames = {".bashrc", ".bash_profile", ".bash_login", ".bash_logout", ".profile", ".zshrc",
                                                          ".zshenv", ".zprofile",     ".zlogin",     ".zlogout",     ".kshrc",   "PKGBUILD"};

// The interpreter a #! line names: the last path component, or the word after env.
// Takes the first word off `line`, leaving the rest trimmed.
std::string_view next_word(std::string_view& line) {
  line = trim(line);
  const auto end = std::min(line.find_first_of(" \t"), line.size());
  const std::string_view word = line.substr(0, end);
  line = trim(line.substr(end));
  return word;
}

Language from_shebang(std::string_view head) {
  if (head.substr(0, 2) != "#!") return Language::none;
  std::string_view line = head.substr(2, head.find('\n') - 2);  // npos - 2 still takes the rest
  std::string_view program = base_name(next_word(line));
  if (program == "env") {
    program = next_word(line);
    while (program.substr(0, 1) == "-") program = next_word(line);  // env -S, env -i
  }
  if (program == "sh" || program == "bash" || program == "zsh" || program == "ksh" || program == "dash" || program == "ash" || program == "mksh") {
    return Language::shell;
  }
  if (program.substr(0, 6) == "python") return Language::python;
  if (program == "node" || program == "nodejs") return Language::javascript;
  return Language::none;
}

}  // namespace

bool is_cpp_source(std::string_view path) {
  const auto language = classify(path, {}, false);
  return language == Language::cpp;
}

Language classify(std::string_view path, std::string_view head, bool headers_are_cpp) {
  const std::string_view name = base_name(path);
  if (name == "CMakeLists.txt") return Language::cmake;
  if (name == "LLMS.yaml") return Language::yaml;
  for (const auto& shell : kShellNames) {
    if (name == shell) return Language::shell;
  }
  const std::string lower = folded(extension(name));
  if (lower == "h") return headers_are_cpp ? Language::cpp : Language::c;
  if (!lower.empty()) {
    for (const auto& [ext, language] : kExtensions) {
      if (lower == ext) return language;
    }
    return from_shebang(head);
  }
  return from_shebang(head);
}

bool is_vendored_directory(std::string_view name) {
  static constexpr std::array<std::string_view, 7> names = {"third_party", "third-party", "thirdparty", "3rdparty", "vendor", "vendored", "node_modules"};
  const std::string lower = folded(name);
  return std::find(names.begin(), names.end(), lower) != names.end();
}

Origin origin(std::string_view path) {
  static constexpr std::array<std::string_view, 6> test_directories = {"test", "tests", "testing", "__tests__", "spec", "specs"};
  static constexpr std::array<std::string_view, 4> test_endings = {"_test", "_tests", "_spec", "_unittest"};
  const std::string lower = folded(path);
  std::string_view rest = lower;
  bool test = false;
  for (std::size_t slash = rest.find('/'); slash != std::string_view::npos; slash = rest.find('/')) {
    const std::string_view part = rest.substr(0, slash);
    if (is_vendored_directory(part)) return Origin::vendored;
    test = test || std::find(test_directories.begin(), test_directories.end(), part) != test_directories.end();
    rest.remove_prefix(slash + 1);
  }
  const std::string_view stem = rest.substr(0, rest.find('.'));
  test = test || stem == "test" || stem == "tests" || stem == "conftest" || stem.starts_with("test_");
  test = test || std::any_of(test_endings.begin(), test_endings.end(), [&](std::string_view ending) { return stem.ends_with(ending); });
  test = test || rest.find(".test.") != std::string_view::npos || rest.find(".spec.") != std::string_view::npos;
  return test ? Origin::test : Origin::own;
}

}  // namespace argus::core

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/lang/project.h"

#include <gtest/gtest.h>

#include <string>

namespace argus::lang {
namespace {

Project read(const std::string& text) {
  std::string error;
  const auto project = read_project(text, error);
  EXPECT_TRUE(project) << error;
  return project.value_or(Project{});
}

std::string refused(const std::string& text) {
  std::string error;
  EXPECT_FALSE(read_project(text, error));
  EXPECT_FALSE(error.empty());
  return error;
}

TEST(Project, ReadsTheProjectAndItsComponents) {
  const Project p = read(
      "# a comment\n"
      "$schema: https://example.org/schema/v1.yaml\n"
      "project:\n"
      "  name: Dannan\n"
      "  description: >-\n"
      "    The core layer,\n"
      "    of the stack.\n"
      "  kind: library\n"
      "  status: alpha\n"
      "  version: \"0.15.0\"\n"
      "  intent:\n"
      "    goals: [a, b]\n"
      "components:\n"
      "  - name: Network\n"
      "    description: Sessions and frames.\n"
      "    path: dannan/net/\n"
      "    interfaces: [Node API]\n"
      "  - name: Node\n"
      "    path: dannan/\n");
  EXPECT_EQ(p.name, "Dannan");
  EXPECT_EQ(p.description, "The core layer, of the stack.");
  EXPECT_EQ(p.kind, "library");
  EXPECT_EQ(p.status, "alpha");
  EXPECT_EQ(p.version, "0.15.0");
  ASSERT_EQ(p.components.size(), 2u);
  EXPECT_EQ(p.components[0].name, "Network");
  EXPECT_EQ(p.components[0].path, "dannan/net");
  EXPECT_TRUE(p.components[0].inside);
  EXPECT_EQ(p.components[0].description, "Sessions and frames.");
  EXPECT_EQ(p.components[1].path, "dannan");
  EXPECT_EQ(p.components[1].description, "");
}

TEST(Project, MakesWhitespaceOneSpace) {
  const Project p = read("project:\n  name: \"  A\\t name \"\n  description: |\n    one\n\n      two\n");
  EXPECT_EQ(p.name, "A name");
  EXPECT_EQ(p.description, "one two");
}

TEST(Project, TakesPathsFromTheRoot) {
  const Project p = read(
      "components:\n"
      "  - {name: a, path: ./lib/net/}\n"
      "  - {name: b, path: .}\n"
      "  - {name: c, path: ./}\n"
      "  - {name: d, path: ../elsewhere}\n"
      "  - {name: e, path: /etc}\n"
      "  - {name: f, path: lib/../../x}\n"
      "  - {name: g, path: tools/argus.cpp}\n"
      "  - {name: h}\n");
  ASSERT_EQ(p.components.size(), 8u);
  EXPECT_EQ(p.components[0].path, "lib/net");
  EXPECT_EQ(p.components[1].path, "");
  EXPECT_EQ(p.components[2].path, "");
  for (std::size_t i = 0; i < 3; ++i) EXPECT_TRUE(p.components[i].inside) << i;
  EXPECT_EQ(p.components[3].path, "../elsewhere");
  EXPECT_FALSE(p.components[3].inside);
  EXPECT_FALSE(p.components[4].inside);
  EXPECT_FALSE(p.components[5].inside);
  EXPECT_EQ(p.components[6].path, "tools/argus.cpp");
  EXPECT_TRUE(p.components[6].inside);
  // A component without a path names no place: it is shown as outside.
  EXPECT_FALSE(p.components[7].inside);
}

TEST(Project, LeavesOutWhatIsNotAString) {
  Project p = read("project:\n  name: [1, 2]\n  kind: {a: b}\n  version: 3\ncomponents:\n  - just a string\n  - {name: [x], path: a}\n  - 7\n");
  EXPECT_EQ(p.name, "");
  EXPECT_EQ(p.kind, "");
  EXPECT_EQ(p.version, "3");  // a scalar is a string in YAML
  ASSERT_EQ(p.components.size(), 1u);
  EXPECT_EQ(p.components[0].name, "");
  EXPECT_EQ(p.components[0].path, "a");
  p = read("project: a string\ncomponents: {not: a list}\n");
  EXPECT_EQ(p.name, "");
  EXPECT_TRUE(p.components.empty());
}

TEST(Project, KeepsTheFirstComponents) {
  std::string text = "components:\n";
  for (int i = 0; i < 300; ++i) text += "  - {name: c" + std::to_string(i) + ", path: p" + std::to_string(i) + "}\n";
  const Project p = read(text);
  ASSERT_EQ(p.components.size(), max_components);
  EXPECT_EQ(p.components.back().name, "c255");
}

TEST(Project, RefusesWhatItCannotRead) {
  EXPECT_EQ(refused(std::string(max_project_bytes + 1, '#')), "over 1 MiB");
  EXPECT_NE(refused("project: [unclosed\n").find("line"), std::string::npos);
  EXPECT_EQ(refused("- a\n- b\n"), "not a mapping");
  EXPECT_EQ(refused(""), "not a mapping");
  EXPECT_FALSE(refused(std::string(100000, '[')).empty());
  EXPECT_FALSE(refused("a: &x [*x]\nb: *y\n").empty());
}

}  // namespace
}  // namespace argus::lang

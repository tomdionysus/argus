//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/core/classify.h"

#include <gtest/gtest.h>

namespace argus::core {
namespace {

TEST(Classify, ExtensionsOfEveryLanguage) {
  EXPECT_EQ(classify("a/b.c", "", false), Language::c);
  EXPECT_EQ(classify("a/b.cpp", "", false), Language::cpp);
  EXPECT_EQ(classify("a/b.HPP", "", false), Language::cpp);
  EXPECT_EQ(classify("b.mjs", "", false), Language::javascript);
  EXPECT_EQ(classify("b.ts", "", false), Language::typescript);
  EXPECT_EQ(classify("b.tsx", "", false), Language::tsx);
  EXPECT_EQ(classify("src/lib.rs", "", false), Language::rust);
  EXPECT_EQ(classify("x.py", "", false), Language::python);
  EXPECT_EQ(classify("x.zsh", "", false), Language::shell);
  EXPECT_EQ(classify("README.md", "", false), Language::markdown);
  EXPECT_EQ(classify("tools/CMakeLists.txt", "", false), Language::cmake);
  EXPECT_EQ(classify("cmake/x.cmake", "", false), Language::cmake);
  EXPECT_EQ(classify("LLMS.yaml", "", false), Language::yaml);
}

TEST(Classify, HeadersFollowTheRepository) {
  EXPECT_EQ(classify("x.h", "", true), Language::cpp);
  EXPECT_EQ(classify("x.h", "", false), Language::c);
  EXPECT_TRUE(is_cpp_source("a.cc"));
  EXPECT_FALSE(is_cpp_source("a.h"));
  EXPECT_FALSE(is_cpp_source("a.c"));
}

TEST(Classify, ShellByNameOrInterpreter) {
  EXPECT_EQ(classify("home/.zshrc", "", false), Language::shell);
  EXPECT_EQ(classify("bin/deploy", "#!/bin/bash\necho\n", false), Language::shell);
  EXPECT_EQ(classify("bin/deploy", "#!/usr/bin/env zsh\n", false), Language::shell);
  EXPECT_EQ(classify("bin/deploy", "#!/usr/bin/env -S bash -e\n", false), Language::shell);
  EXPECT_EQ(classify("bin/tool", "#! /usr/bin/env python3\n", false), Language::python);
  EXPECT_EQ(classify("bin/tool", "#!/usr/bin/env node", false), Language::javascript);
}

TEST(Classify, EverythingElseIsPlainText) {
  EXPECT_EQ(classify("notes.txt", "", false), Language::none);
  EXPECT_EQ(classify("Makefile", "all:\n", false), Language::none);
  EXPECT_EQ(classify("bin/tool", "#!/usr/bin/perl\n", false), Language::none);
  EXPECT_EQ(classify(".gitignore", "", false), Language::none);
  EXPECT_EQ(classify("x", "#!", false), Language::none);
}

// Where a file stands, by its path alone: a test by a directory or by its name.
TEST(Origin, ATestByItsDirectoryOrItsName) {
  EXPECT_EQ(origin("argus/test/refs_test.cpp"), Origin::test);
  EXPECT_EQ(origin("tests/unit/a.py"), Origin::test);
  EXPECT_EQ(origin("src/__tests__/a.js"), Origin::test);
  EXPECT_EQ(origin("spec/models/user.rb"), Origin::test);
  EXPECT_EQ(origin("src/session_test.cpp"), Origin::test);
  EXPECT_EQ(origin("src/session_unittest.cc"), Origin::test);
  EXPECT_EQ(origin("src/session.test.ts"), Origin::test);
  EXPECT_EQ(origin("src/session.spec.ts"), Origin::test);
  EXPECT_EQ(origin("pkg/test_session.py"), Origin::test);
  EXPECT_EQ(origin("pkg/conftest.py"), Origin::test);
  EXPECT_EQ(origin("Tests/SessionTests.swift"), Origin::test);  // case is ignored
}

// Vendored code by a directory, whatever is under it: a library's own tests are vendored.
TEST(Origin, VendoredByADirectoryAndItWins) {
  EXPECT_EQ(origin("third_party/tree-sitter/lib/src/parser.c"), Origin::vendored);
  EXPECT_EQ(origin("vendor/golang.org/x/net/http2/frame.go"), Origin::vendored);
  EXPECT_EQ(origin("web/node_modules/left-pad/index.js"), Origin::vendored);
  EXPECT_EQ(origin("third_party/googletest/test/gtest_test.cc"), Origin::vendored);
  EXPECT_EQ(origin("tests/vendor/fixture.c"), Origin::vendored);
}

// Everything else is the project's own: a name that only holds one of the words is not a test,
// and a file is not a directory.
TEST(Origin, OwnCodeOtherwise) {
  EXPECT_EQ(origin("argus/query/refs.cpp"), Origin::own);
  EXPECT_EQ(origin("src/contest.cpp"), Origin::own);
  EXPECT_EQ(origin("latest/attest.c"), Origin::own);
  EXPECT_EQ(origin("src/testing_tools.cpp"), Origin::own);
  EXPECT_EQ(origin("src/vendor.cpp"), Origin::own);
  EXPECT_EQ(origin("vendors/list.py"), Origin::own);
  EXPECT_EQ(origin("main.c"), Origin::own);
}

}  // namespace
}  // namespace argus::core

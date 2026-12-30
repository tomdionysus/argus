//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/test/fakes/fake_files.h"

#include <gtest/gtest.h>

#include "argus/test/fakes/fakes.h"

namespace argus::test {
namespace {

TEST(FakeFiles, BehavesLikeAFileSystem) {
  FakeFiles files;
  files.put("/r/src/a.cpp", "int a;");
  files.put("/r/src/sub/b.h", "int b;");
  files.put("/r/README.md", "# R");
  EXPECT_TRUE(files.stat("/r/src").directory);
  EXPECT_TRUE(files.stat("/r/src/a.cpp").regular);
  EXPECT_EQ(files.stat("/r/src/a.cpp").size, 6u);
  EXPECT_FALSE(files.stat("/r/missing").exists);
  EXPECT_EQ(files.read("/r/src/a.cpp", 3).value(), "int");
  EXPECT_FALSE(files.read("/r/missing", 10).has_value());
  const auto entries = files.list("/r/src");
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0].name, "a.cpp");
  EXPECT_TRUE(entries[0].regular);
  EXPECT_EQ(entries[1].name, "sub");
  EXPECT_TRUE(entries[1].directory);
  const auto mapped = files.map("/r/README.md");
  ASSERT_NE(mapped, nullptr);
  files.put("/r/README.md", "changed");
  EXPECT_EQ(mapped->bytes(), "# R");  // a mapping keeps what it saw
  EXPECT_EQ(files.writes(), 0u);
  files.write_atomic("/c/x", "y");
  files.remove("/r/src");
  EXPECT_FALSE(files.stat("/r/src/sub/b.h").exists);
  EXPECT_EQ(files.writes(), 2u);
  files.hold_lock("/c/lock", true);
  EXPECT_EQ(files.lock("/c/lock", std::chrono::milliseconds(5)), nullptr);
  files.hold_lock("/c/lock", false);
  EXPECT_NE(files.lock("/c/lock", std::chrono::milliseconds(5)), nullptr);
}

TEST(FakeFiles, AppendAddsToTheEnd) {
  FakeFiles files;
  files.append("/a/log", "one\n");
  files.append("/a/log", "two\n");
  EXPECT_EQ(files.bytes_of("/a/log"), "one\ntwo\n");
  EXPECT_EQ(files.writes(), 2u);
}

TEST(FakeProcess, AnswersFromItsScript) {
  FakeProcess process;
  process.answer("git ls-files -z", std::string("a\0b\0", 4));
  const auto known = process.run({"git", "ls-files", "-z"}, "/r", std::chrono::seconds(1), 1000);
  EXPECT_TRUE(known.started);
  EXPECT_EQ(known.out.size(), 4u);
  EXPECT_FALSE(process.run({"hg", "status"}, "/r", std::chrono::seconds(1), 1000).started);
  ASSERT_EQ(process.calls.size(), 2u);
  EXPECT_EQ(process.calls[0], "/r: git ls-files -z");
}

}  // namespace
}  // namespace argus::test

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/file_set.h"

#include <gtest/gtest.h>

#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::index {
namespace {

const std::string kGit = "git ls-files -z --cached --others --exclude-standard";

std::string nul_joined(const std::vector<std::string>& paths) {
  std::string out;
  for (const auto& p : paths) out += p + '\0';
  return out;
}

TEST(FindRoot, NearestGitAtOrAbove) {
  test::FakeFiles files;
  files.make_directories("/w/repo/.git");
  files.make_directories("/w/repo/src/deep");
  EXPECT_EQ(find_root(files, "/w/repo/src/deep"), "/w/repo");
  EXPECT_EQ(find_root(files, "/w/repo"), "/w/repo");
  EXPECT_EQ(find_root(files, "/w/repo/src/deep/"), "/w/repo");
}

TEST(FindRoot, AWorktreeIsItsOwnRoot) {
  test::FakeFiles files;
  files.make_directories("/w/repo/.git");
  files.put("/w/repo/trees/feature/.git", "gitdir: /w/repo/.git/worktrees/feature\n");
  files.make_directories("/w/repo/trees/feature/src");
  EXPECT_EQ(find_root(files, "/w/repo/trees/feature/src"), "/w/repo/trees/feature");
}

TEST(FindRoot, NoRepositoryMeansTheStartingDirectory) {
  test::FakeFiles files;
  files.make_directories("/w/plain/sub");
  EXPECT_EQ(find_root(files, "/w/plain/sub"), "/w/plain/sub");
}

TEST(Excluded, WholeComponentsOnly) {
  EXPECT_TRUE(excluded("third_party/x.c", "third_party"));
  EXPECT_TRUE(excluded("third_party", "third_party"));
  EXPECT_TRUE(excluded("build/fetch/a", "build/fetch/"));
  EXPECT_FALSE(excluded("third_party_tools/x.c", "third_party"));
  EXPECT_FALSE(excluded("src/third_party/x.c", "third_party"));
  EXPECT_FALSE(excluded("a", ""));
}

TEST(FileSet, AsksGitForTrackedAndUntrackedNotIgnored) {
  test::FakeFiles files;
  test::FakeProcess process;
  files.make_directories("/r/.git");
  process.answer(kGit, nul_joined({"src/b.c", "README.md", "src/a.c", "src/a.c"}));
  FileSet set(files, process);
  const FileList list = set.list("/r", {});
  ASSERT_TRUE(list.ok) << list.error;
  EXPECT_TRUE(list.from_git);
  EXPECT_EQ(list.paths, (std::vector<std::string>{"README.md", "src/a.c", "src/b.c"}));
  ASSERT_EQ(process.calls.size(), 1u);
  EXPECT_EQ(process.calls[0], "/r: " + kGit);
}

TEST(FileSet, AppliesTheExclusions) {
  test::FakeFiles files;
  test::FakeProcess process;
  files.make_directories("/r/.git");
  process.answer(kGit, nul_joined({"third_party/t.c", "src/a.c", "build/fetch/x.c", "build/keep.c"}));
  FileSet set(files, process);
  const FileList list = set.list("/r", {.exclusions = {"third_party", "build/fetch"}});
  ASSERT_TRUE(list.ok) << list.error;
  EXPECT_EQ(list.paths, (std::vector<std::string>{"build/keep.c", "src/a.c"}));
}

TEST(FileSet, WalksATreeThatIsNotARepository) {
  test::FakeFiles files;
  test::FakeProcess process;
  files.put("/r/main.py", "");
  files.put("/r/lib/util.py", "");
  files.put("/r/node_modules/dep/index.js", "");
  files.put("/r/.venv/bin/python", "");
  files.put("/r/__pycache__/a.pyc", "");
  files.put("/r/docs/build.md", "");
  // build, out, dist and target are left out only when a build tool has marked them as its own:
  // the names are also used for source, as Boost's tools/build is (Tom, 2026-12-30).
  files.put("/r/build/CMakeCache.txt", "");
  files.put("/r/build/out.o", "");
  files.put("/r/target/CACHEDIR.TAG", "");
  files.put("/r/target/debug/x", "");
  files.put("/r/sub/out/build.ninja", "");
  files.put("/r/web/dist/.ninja_log", "");
  files.put("/r/tools/build/src/engine.cpp", "");
  files.put("/r/dist/notes.txt", "");
  FileSet set(files, process);
  const FileList list = set.list("/r", {});
  ASSERT_TRUE(list.ok) << list.error;
  EXPECT_FALSE(list.from_git);
  EXPECT_EQ(list.paths, (std::vector<std::string>{"dist/notes.txt", "docs/build.md", "lib/util.py", "main.py", "tools/build/src/engine.cpp"}));
  EXPECT_TRUE(process.calls.empty());
}

TEST(FileSet, WalksWhenGitCannotAnswer) {
  test::FakeFiles files;
  test::FakeProcess process;  // git is not scripted: it does not start
  files.make_directories("/r/.git/objects");
  files.put("/r/.git/HEAD", "ref: refs/heads/main\n");
  files.put("/r/a.rs", "");
  FileSet set(files, process);
  const FileList list = set.list("/r", {});
  ASSERT_TRUE(list.ok) << list.error;
  EXPECT_FALSE(list.from_git);
  EXPECT_EQ(list.paths, (std::vector<std::string>{"a.rs"}));
  EXPECT_NE(list.note.find("git"), std::string::npos);
}

TEST(FileSet, RefusesATreeOverTheBoundAndSaysHowToNarrowIt) {
  test::FakeFiles files;
  test::FakeProcess process;
  files.make_directories("/r/.git");
  process.answer(kGit, nul_joined({"a", "b", "c", "d"}));
  FileSet set(files, process);
  const FileList list = set.list("/r", {.max_files = 3});
  EXPECT_FALSE(list.ok);
  EXPECT_NE(list.error.find("4 files"), std::string::npos) << list.error;
  EXPECT_NE(list.error.find("config.yaml"), std::string::npos) << list.error;
  EXPECT_TRUE(set.list("/r", {.exclusions = {"d"}, .max_files = 3}).ok);
}

TEST(FileSet, AWalkStopsAtTheBound) {
  test::FakeFiles files;
  test::FakeProcess process;
  for (int i = 0; i < 10; ++i) files.put("/r/d" + std::to_string(i) + "/f", "");
  FileSet set(files, process);
  const FileList list = set.list("/r", {.max_files = 5});
  EXPECT_FALSE(list.ok);
  EXPECT_NE(list.error.find("more than 5 files"), std::string::npos) << list.error;
}

}  // namespace
}  // namespace argus::index

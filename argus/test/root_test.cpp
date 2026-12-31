//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/index/root.h"

#include <gtest/gtest.h>

#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::index {
namespace {

// A session in /w/devroot/app/src, whose root is /w/devroot/app, beside other repositories.
struct Rig {
  test::FakeFiles files;
  test::FakeProcess process;  // git is not scripted unless a test says: it does not start
  Config config;
  const std::string cwd = "/w/devroot/app/src";
  const std::string session = "/w/devroot/app";

  Rig() {
    files.make_directories("/w/devroot/app/.git");
    files.make_directories("/w/devroot/app/src");
    files.put("/w/devroot/app/trees/feature/.git", "gitdir: /w/devroot/app/.git/worktrees/feature\n");
    files.make_directories("/w/devroot/app/trees/feature/lib");
    files.make_directories("/w/devroot/other/.git");
    files.make_directories("/w/devroot/other/src/deep");
    files.make_directories("/w/devrootish/.git");
    files.make_directories("/elsewhere/repo/.git");
    files.put("/w/devroot/other/README", "hello\n");
  }

  std::optional<std::string> resolve(std::string_view requested, std::string& error) {
    return resolve_root(files, process, config, cwd, session, requested, error);
  }
};

TEST(ResolveRoot, APathGoesToTheTopOfItsWorkTree) {
  Rig rig;
  rig.config.allow = {"/w/devroot"};
  std::string error;
  EXPECT_EQ(rig.resolve("/w/devroot/other/src/deep", error), "/w/devroot/other") << error;
  EXPECT_EQ(rig.resolve("/w/devroot/other/", error), "/w/devroot/other") << error;
  EXPECT_EQ(rig.resolve("/w/devroot/app/trees/feature/lib", error), "/w/devroot/app/trees/feature") << error;
}

// A directory the work tree above it ignores is in no work tree: it is its own root, as a
// directory under no `.git` is, and is never answered from the tree around it (Macha's extract
// under build/scratch, answered from the main checkout in 0.1.11).
TEST(ResolveRoot, ADirectoryItsWorkTreeIgnoresIsItsOwnRoot) {
  Rig rig;
  rig.files.make_directories("/w/devroot/app/build/scratch/extract/lib");
  rig.process.answer("git check-ignore -q -- /w/devroot/app/build/scratch/extract", "", 0);
  std::string error;
  EXPECT_EQ(rig.resolve("/w/devroot/app/build/scratch/extract", error), "/w/devroot/app/build/scratch/extract") << error;
  EXPECT_EQ(rig.resolve("../build/scratch/extract/", error), "/w/devroot/app/build/scratch/extract") << error;
  ASSERT_FALSE(rig.process.calls.empty());
  EXPECT_EQ(rig.process.calls.front(), "/w/devroot/app: git check-ignore -q -- /w/devroot/app/build/scratch/extract");
}

// A directory its work tree holds still goes to the top, and so does one git cannot speak of.
TEST(ResolveRoot, ADirectoryItsWorkTreeHoldsGoesToTheTop) {
  Rig rig;
  rig.process.answer("git check-ignore -q -- /w/devroot/app/src", "", 1);
  std::string error;
  EXPECT_EQ(rig.resolve("/w/devroot/app/src", error), "/w/devroot/app") << error;
  rig.files.make_directories("/w/devroot/app/docs");
  EXPECT_EQ(rig.resolve("/w/devroot/app/docs", error), "/w/devroot/app") << error;  // git does not start
  rig.process.answer("git check-ignore -q -- /w/devroot/app/docs", "", 128, "fatal: not a git repository");
  EXPECT_EQ(rig.resolve("/w/devroot/app/docs", error), "/w/devroot/app") << error;
}

// The top of a work tree, and a directory under no work tree, are taken without asking git.
TEST(ResolveRoot, ATopIsTakenWithoutAskingGit) {
  Rig rig;
  rig.config.allow = {"/w/devroot", "/plain"};
  rig.files.make_directories("/plain/tree/src");
  std::string error;
  EXPECT_EQ(rig.resolve("/w/devroot/other", error), "/w/devroot/other") << error;
  EXPECT_EQ(rig.resolve("/plain/tree/src", error), "/plain/tree/src") << error;
  EXPECT_TRUE(rig.process.calls.empty());
}

TEST(ResolveRoot, ARelativePathIsFromTheSessionsDirectory) {
  Rig rig;
  rig.config.allow = {"/w/devroot"};
  std::string error;
  EXPECT_EQ(rig.resolve("../../other/src", error), "/w/devroot/other") << error;
  EXPECT_EQ(rig.resolve("../trees/feature", error), "/w/devroot/app/trees/feature") << error;
  EXPECT_EQ(rig.resolve(".", error), "/w/devroot/app") << error;
}

TEST(ResolveRoot, WithNoAllowOnlyRootsInsideTheSessionsOwnAreTaken) {
  Rig rig;
  std::string error;
  EXPECT_EQ(rig.resolve("/w/devroot/app/trees/feature", error), "/w/devroot/app/trees/feature") << error;
  EXPECT_EQ(rig.resolve("/w/devroot/app", error), "/w/devroot/app") << error;
  EXPECT_FALSE(rig.resolve("/w/devroot/other", error));
  EXPECT_NE(error.find("/w/devroot/other"), std::string::npos) << error;
  EXPECT_NE(error.find("allow"), std::string::npos) << error;
}

TEST(ResolveRoot, ARootOutsideTheAllowedPrefixesIsRefusedNamingThem) {
  Rig rig;
  rig.config.allow = {"/w/devroot", "/w/notes"};
  std::string error;
  EXPECT_FALSE(rig.resolve("/elsewhere/repo", error));
  EXPECT_NE(error.find("/elsewhere/repo"), std::string::npos) << error;
  EXPECT_NE(error.find("/w/devroot"), std::string::npos) << error;
  EXPECT_NE(error.find("/w/notes"), std::string::npos) << error;
}

TEST(ResolveRoot, APrefixIsMatchedByWholeComponents) {
  Rig rig;
  rig.config.allow = {"/w/devroot"};
  std::string error;
  EXPECT_FALSE(rig.resolve("/w/devrootish", error));
  rig.config.allow = {"/w/devroot/"};
  EXPECT_EQ(rig.resolve("/w/devroot/other", error), "/w/devroot/other") << error;
}

TEST(ResolveRoot, LinksAreResolvedBeforeTheAllowListIsRead) {
  Rig rig;
  rig.config.allow = {"/w/devroot"};
  rig.files.alias("/w/devroot/away", "/elsewhere");
  std::string error;
  EXPECT_FALSE(rig.resolve("/w/devroot/away/repo", error));
  EXPECT_NE(error.find("/elsewhere/repo"), std::string::npos) << error;
  rig.files.alias("/link", "/w/devroot");
  EXPECT_EQ(rig.resolve("/link/other", error), "/w/devroot/other") << error;
}

TEST(ResolveRoot, AMissingPathOrAFileIsAnError) {
  Rig rig;
  rig.config.allow = {"/w/devroot"};
  std::string error;
  EXPECT_FALSE(rig.resolve("/w/devroot/nothing", error));
  EXPECT_NE(error.find("/w/devroot/nothing"), std::string::npos) << error;
  EXPECT_NE(error.find("no such directory"), std::string::npos) << error;
  EXPECT_FALSE(rig.resolve("/w/devroot/other/README", error));
  EXPECT_NE(error.find("is a file"), std::string::npos) << error;
  EXPECT_FALSE(rig.resolve("", error));
}

TEST(ResolveRoot, ATreeIsTakenByNameAsItStandsAndMustBeAllowed) {
  Rig rig;
  rig.files.make_directories("/usr/include/dannan/net");
  rig.config.trees = {{"dannan-include", "/usr/include/dannan"}, {"other", "/w/devroot/other/src"}};
  std::string error;
  EXPECT_FALSE(rig.resolve("dannan-include", error));
  EXPECT_NE(error.find("allow"), std::string::npos) << error;
  rig.config.allow = {"/w/devroot", "/usr/include"};
  EXPECT_EQ(rig.resolve("dannan-include", error), "/usr/include/dannan") << error;
  // A tree is the directory named, not the work tree above it.
  EXPECT_EQ(rig.resolve("other", error), "/w/devroot/other/src") << error;
  rig.config.trees = {{"gone", "/w/devroot/gone"}};
  EXPECT_FALSE(rig.resolve("gone", error));
  EXPECT_NE(error.find("gone"), std::string::npos) << error;
}

TEST(ResolveRoot, RootsInsideTheSessionsOwnAreTakenWhateverTheList) {
  Rig rig;
  rig.config.allow = {"/elsewhere"};
  std::string error;
  EXPECT_EQ(rig.resolve("/w/devroot/app/src", error), "/w/devroot/app") << error;
  EXPECT_EQ(rig.resolve("/w/devroot/app/trees/feature", error), "/w/devroot/app/trees/feature") << error;
  EXPECT_EQ(rig.resolve("/elsewhere/repo", error), "/elsewhere/repo") << error;
  EXPECT_FALSE(rig.resolve("/w/devroot/other", error));
}

TEST(ReadHead, ABranchGivesItsNameAndShortHash) {
  test::FakeFiles files;
  files.put("/r/.git/HEAD", "ref: refs/heads/develop\n");
  files.put("/r/.git/refs/heads/develop", "e64a1ca9f00dbeefe64a1ca9f00dbeefe64a1ca9\n");
  EXPECT_EQ(read_head(files, "/r"), "develop e64a1ca");
}

TEST(ReadHead, APackedRefIsRead) {
  test::FakeFiles files;
  files.put("/r/.git/HEAD", "ref: refs/heads/main\n");
  files.put("/r/.git/packed-refs",
            "# pack-refs with: peeled fully-peeled sorted\n"
            "1111111aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa refs/heads/develop\n"
            "f8fba94bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb refs/heads/main\n");
  EXPECT_EQ(read_head(files, "/r"), "main f8fba94");
}

TEST(ReadHead, ADetachedHeadIsItsShortHash) {
  test::FakeFiles files;
  files.put("/r/.git/HEAD", "347425dcccccccccccccccccccccccccccccccccc\n");
  EXPECT_EQ(read_head(files, "/r"), "347425d");
}

TEST(ReadHead, AWorktreeReadsItsOwnHeadAndTheCommonRefs) {
  test::FakeFiles files;
  files.put("/r/trees/f/.git", "gitdir: /r/.git/worktrees/f\n");
  files.put("/r/.git/worktrees/f/HEAD", "ref: refs/heads/feature/f\n");
  files.put("/r/.git/worktrees/f/commondir", "../..\n");
  files.put("/r/.git/refs/heads/feature/f", "abcdef0123456789abcdef0123456789abcdef01\n");
  EXPECT_EQ(read_head(files, "/r/trees/f"), "feature/f abcdef0");
}

TEST(ReadHead, NoRepositoryOrAnUnbornBranchGivesWhatItCan) {
  test::FakeFiles files;
  files.make_directories("/plain");
  EXPECT_EQ(read_head(files, "/plain"), "");
  files.put("/new/.git/HEAD", "ref: refs/heads/main\n");
  EXPECT_EQ(read_head(files, "/new"), "main");
}

}  // namespace
}  // namespace argus::index

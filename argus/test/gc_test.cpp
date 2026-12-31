//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/store/gc.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <utility>

#include "argus/store/store.h"
#include "argus/test/fakes/fake_files.h"

namespace argus::store {
namespace {

using namespace std::chrono_literals;

const std::string kCache = "/cache/argus";
constexpr std::int64_t kNow = 1'798'502'400;  // 2026-12-29T00:00:00Z
constexpr std::int64_t kDay = 86400;

GcRequest sweep(std::vector<std::string> roots = {}) { return {kNow, 30 * kDay, std::move(roots)}; }

// A store as a publish leaves it: its root, a manifest and one segment. Another format's store
// lives under that format's directory; the empty format is the flat layout 0.1.0 wrote.
std::string make_store(test::FakeFiles& files, const std::string& root, std::size_t segment_bytes = 100,
                       const std::optional<std::string>& format = std::nullopt) {
  const std::string directory = !format           ? store_directory(kCache, root)
                                : format->empty() ? kCache + "/" + store_name(root)
                                                  : kCache + "/" + *format + "/" + store_name(root);
  files.put(directory + "/root", root + "\n");
  files.put(directory + "/manifest", format_manifest(Manifest{1, {"0000000000000001.seg"}}));
  files.put(directory + "/0000000000000001.seg", std::string(segment_bytes, 'x'));
  files.put(directory + "/lock", "");
  files.put(directory + "/used", std::to_string(kNow - kDay) + "\n");
  return directory;
}

TEST(Gc, RemovesTheStoresOfRootsThatAreGone) {
  test::FakeFiles files;
  files.put("/work/alive/main.c", "int main;\n");
  const std::string alive = make_store(files, "/work/alive");
  const std::string gone = make_store(files, "/work/gone", 1000);

  const GcReport report = collect_garbage(files, kCache, sweep(), 100ms);

  ASSERT_EQ(report.removed.size(), 1u);
  EXPECT_EQ(report.removed[0].directory, gone);
  EXPECT_EQ(report.removed[0].root, "/work/gone");
  EXPECT_EQ(report.removed[0].reason, "its root is gone");
  EXPECT_GE(report.removed[0].bytes, 1000u);
  EXPECT_EQ(report.kept, 1u);
  EXPECT_TRUE(report.busy.empty());
  EXPECT_FALSE(files.has(gone + "/0000000000000001.seg"));
  EXPECT_FALSE(files.has(gone + "/root"));
  EXPECT_TRUE(files.has(alive + "/0000000000000001.seg"));
}

TEST(Gc, RemovesStoresThatNameNoRootOrTheWrongOne) {
  test::FakeFiles files;
  files.put("/work/a/x.c", "int x;\n");
  files.put("/work/b/y.c", "int y;\n");
  // Left by a writer that died before its first manifest.
  const std::string orphan = kCache + "/" + format_name() + "/00000000000000aa";
  files.put(orphan + "/0000000000000001.seg", "partial");
  // Names a root that lives, but is not the store that root's hash leads to.
  const std::string misnamed = kCache + "/" + format_name() + "/00000000000000bb";
  files.put(misnamed + "/root", "/work/b\n");

  const GcReport report = collect_garbage(files, kCache, sweep(), 100ms);

  ASSERT_EQ(report.removed.size(), 2u);
  EXPECT_EQ(report.removed[0].directory, orphan);
  EXPECT_EQ(report.removed[0].reason, "it names no root");
  EXPECT_EQ(report.removed[1].directory, misnamed);
  EXPECT_EQ(report.removed[1].reason, "it is not the store of /work/b");
  EXPECT_FALSE(files.has(orphan + "/0000000000000001.seg"));
  EXPECT_FALSE(files.has(misnamed + "/root"));
}

// An older format's directory, once its last store has gone, goes too; the current one stays,
// empty or not, and so does an older one that still holds a store (the filed f1.1.1 to f1.1.4).
TEST(Gc, RemovesAnOldFormatsDirectoryOnceItIsEmpty) {
  test::FakeFiles files;
  files.make_directories(kCache + "/f1.1.1");
  files.make_directories(kCache + "/f1.1.4-0.1.8");
  files.make_directories(kCache + "/" + format_name());
  files.put("/work/a/x.c", "int x;\n");
  const std::string held = kCache + "/f1.1.2/" + store_name("/work/a");
  files.put(held + "/root", "/work/a\n");
  files.put(held + "/used", std::to_string(sweep().now) + "\n");

  const GcReport report = collect_garbage(files, kCache, sweep(), 100ms);

  EXPECT_TRUE(report.removed.empty()) << "no index went";
  EXPECT_EQ(report.formats, (std::vector<std::string>{kCache + "/f1.1.1", kCache + "/f1.1.4-0.1.8"}));
  EXPECT_FALSE(files.stat(kCache + "/f1.1.1").directory);
  EXPECT_TRUE(files.stat(kCache + "/" + format_name()).directory);
  EXPECT_TRUE(files.stat(held).directory);
}

TEST(Gc, LeavesWhatIsBusyOrNotAStore) {
  test::FakeFiles files;
  // A first publish under way: the lock is held and the root not yet written.
  const std::string writing = kCache + "/" + format_name() + "/00000000000000cc";
  files.put(writing + "/0000000000000001.seg", "partial");
  files.put(writing + "/lock", "");
  files.hold_lock(writing + "/lock", true);
  // Whatever else is in the cache is not Argus's to remove.
  files.put(kCache + "/notes/readme.txt", "mine");
  files.put(kCache + "/stray.txt", "mine");
  files.put(kCache + "/f1.x.1/0123456789abcdef/root", "/work/x\n");

  const GcReport report = collect_garbage(files, kCache, sweep(), 10ms);

  EXPECT_TRUE(report.removed.empty());
  EXPECT_EQ(report.kept, 0u);
  ASSERT_EQ(report.busy.size(), 1u);
  EXPECT_EQ(report.busy[0], writing);
  EXPECT_TRUE(files.has(writing + "/0000000000000001.seg"));
  EXPECT_TRUE(files.has(kCache + "/notes/readme.txt"));
  EXPECT_TRUE(files.has(kCache + "/stray.txt"));
  EXPECT_TRUE(files.has(kCache + "/f1.x.1/0123456789abcdef/root"));
}

TEST(Gc, AnEmptyOrMissingCacheHasNothingToDo) {
  test::FakeFiles files;
  const GcReport report = collect_garbage(files, kCache, sweep(), 10ms);
  EXPECT_TRUE(report.removed.empty());
  EXPECT_EQ(report.kept, 0u);
  EXPECT_TRUE(report.busy.empty());
}

TEST(Gc, AgesOutWhatIsUnused) {
  test::FakeFiles files;
  files.put("/work/old/a.c", "int a;\n");
  files.put("/work/new/b.c", "int b;\n");
  files.put("/work/unstamped/c.c", "int c;\n");
  const std::string old_store = make_store(files, "/work/old");
  files.put(old_store + "/used", std::to_string(kNow - 31 * kDay) + "\n");
  const std::string new_store = make_store(files, "/work/new");
  files.put(new_store + "/used", std::to_string(kNow - 29 * kDay) + "\n");
  // A store from before the stamp, or with one that does not read, starts ageing now.
  const std::string unstamped = make_store(files, "/work/unstamped");
  files.erase(unstamped + "/used");

  const GcReport report = collect_garbage(files, kCache, sweep(), 100ms);

  ASSERT_EQ(report.removed.size(), 1u);
  EXPECT_EQ(report.removed[0].directory, old_store);
  EXPECT_EQ(report.removed[0].reason, "unused for 31 days");
  EXPECT_EQ(report.kept, 2u);
  EXPECT_TRUE(files.has(new_store + "/0000000000000001.seg"));
  EXPECT_EQ(files.bytes_of(unstamped + "/used"), std::to_string(kNow) + "\n");
}

TEST(Gc, ForgetsTheRootsItIsGiven) {
  test::FakeFiles files;
  files.put("/work/a/x.c", "int x;\n");
  files.put("/work/b/y.c", "int y;\n");
  const std::string a = make_store(files, "/work/a");
  const std::string b = make_store(files, "/work/b");
  const std::string old_store = make_store(files, "/work/old");  // its root is gone, but it was not named

  const GcReport report = collect_garbage(files, kCache, sweep({"/work/a", "/work/none"}), 100ms);

  ASSERT_EQ(report.removed.size(), 1u);
  EXPECT_EQ(report.removed[0].directory, a);
  EXPECT_EQ(report.removed[0].root, "/work/a");
  EXPECT_EQ(report.removed[0].reason, "forgotten on request");
  ASSERT_EQ(report.unknown.size(), 1u);
  EXPECT_EQ(report.unknown[0], "/work/none");
  EXPECT_TRUE(files.has(b + "/0000000000000001.seg"));
  EXPECT_TRUE(files.has(old_store + "/0000000000000001.seg"));
}

TEST(Gc, ForgetsTheRootAPathLeadsTo) {
  test::FakeFiles files;
  files.put("/real/repo/.git/HEAD", "ref: refs/heads/main\n");
  files.put("/real/repo/src/a.c", "int a;\n");
  files.alias("/link", "/real");
  const std::string repo = make_store(files, "/real/repo");

  // Through a link and from below, as a command run there would find it.
  const GcReport report = collect_garbage(files, kCache, sweep({"/link/repo/src"}), 100ms);

  ASSERT_EQ(report.removed.size(), 1u);
  EXPECT_EQ(report.removed[0].directory, repo);
  EXPECT_EQ(report.removed[0].root, "/real/repo");
  EXPECT_TRUE(report.unknown.empty());
}

// After an upgrade the old format's stores age out by the same rules, once no old server uses them.
TEST(Gc, SweepsTheStoresOfEveryFormat) {
  test::FakeFiles files;
  files.put("/work/a/x.c", "int x;\n");
  files.put("/work/b/y.c", "int y;\n");
  const std::string current = make_store(files, "/work/a");
  const std::string old_idle = make_store(files, "/work/a", 100, "f0.9.9");
  files.put(old_idle + "/used", std::to_string(kNow - 31 * kDay) + "\n");
  const std::string old_busy = make_store(files, "/work/b", 100, "f0.9.9");
  const std::string old_gone = make_store(files, "/work/gone", 100, "f0.9.9");
  const std::string flat_idle = make_store(files, "/work/b", 100, "");
  files.put(flat_idle + "/used", std::to_string(kNow - 40 * kDay) + "\n");
  // A store under another format that its root's hash does not lead to.
  const std::string misnamed = kCache + "/f0.9.9/00000000000000bb";
  files.put(misnamed + "/root", "/work/a\n");

  const GcReport report = collect_garbage(files, kCache, sweep(), 100ms);

  std::vector<std::pair<std::string, std::string>> removed;
  for (const auto& r : report.removed) removed.emplace_back(r.directory, r.reason);
  ASSERT_EQ(removed.size(), 4u);
  EXPECT_EQ(removed[0], std::make_pair(flat_idle, std::string("unused for 40 days"))) << "the flat layout first";
  std::sort(removed.begin(), removed.end());
  std::vector<std::pair<std::string, std::string>> expected{
      {flat_idle, "unused for 40 days"},
      {misnamed, "it is not the store of /work/a"},
      {old_gone, "its root is gone"},
      {old_idle, "unused for 31 days"},
  };
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(removed, expected);
  EXPECT_EQ(report.kept, 2u);
  EXPECT_TRUE(files.has(current + "/0000000000000001.seg"));
  EXPECT_TRUE(files.has(old_busy + "/0000000000000001.seg"));
}

TEST(Gc, ForgetsARootInEveryFormat) {
  test::FakeFiles files;
  files.put("/work/a/x.c", "int x;\n");
  files.put("/work/b/y.c", "int y;\n");
  const std::string current = make_store(files, "/work/a");
  const std::string old_store = make_store(files, "/work/a", 100, "f0.9.9");
  const std::string flat = make_store(files, "/work/a", 100, "");
  const std::string other = make_store(files, "/work/b", 100, "f0.9.9");

  const GcReport report = collect_garbage(files, kCache, sweep({"/work/a"}), 100ms);

  ASSERT_EQ(report.removed.size(), 3u);
  EXPECT_EQ(report.removed[0].directory, flat);
  EXPECT_EQ(report.removed[1].directory, old_store);
  EXPECT_EQ(report.removed[2].directory, current);
  for (const auto& r : report.removed) EXPECT_EQ(r.reason, "forgotten on request");
  EXPECT_TRUE(report.unknown.empty());
  EXPECT_TRUE(files.has(other + "/0000000000000001.seg"));
}

TEST(Gc, AStoreNotesItsUseAtMostDaily) {
  test::FakeFiles files;
  Store store(files, kCache + "/0123456789abcdef", "/work/a");
  store.note_use(kNow);
  EXPECT_EQ(files.bytes_of(kCache + "/0123456789abcdef/used"), std::to_string(kNow) + "\n");
  const std::size_t writes = files.writes();
  store.note_use(kNow + kDay - 1);
  EXPECT_EQ(files.writes(), writes);
  store.note_use(kNow + kDay);
  EXPECT_EQ(files.bytes_of(kCache + "/0123456789abcdef/used"), std::to_string(kNow + kDay) + "\n");
}

}  // namespace
}  // namespace argus::store

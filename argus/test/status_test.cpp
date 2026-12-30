//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/query/status.h"

#include <gtest/gtest.h>

#include "argus/index/locations.h"
#include "argus/test/fakes/fake_files.h"
#include "argus/test/fakes/fakes.h"

namespace argus::query {
namespace {

using namespace std::chrono_literals;

TEST(Locations, XdgFirstThenHome) {
  test::FakeEnvironment env;
  EXPECT_FALSE(index::locate(env));
  env.values["HOME"] = "/home/u";
  auto where = index::locate(env);
  ASSERT_TRUE(where);
  EXPECT_EQ(where->cache, "/home/u/.cache/argus");
  EXPECT_EQ(where->config, "/home/u/.config/argus/config.yaml");
  env.values["XDG_CACHE_HOME"] = "/x/cache";
  env.values["XDG_CONFIG_HOME"] = "relative/is/ignored";
  where = index::locate(env);
  EXPECT_EQ(where->cache, "/x/cache/argus");
  EXPECT_EQ(where->config, "/home/u/.config/argus/config.yaml");
}

TEST(Status, SaysWhatIsHeldAndWhatWasLeftOut) {
  test::FakeFiles files;
  store::Store store(files, "/c/s", "/w/r");
  store.publish(
      [](const store::Snapshot&) -> std::optional<std::string> {
        store::SegmentWriter w;
        const auto add = [&](std::string_view path, core::FileKind kind, core::Language language, std::uint64_t size) {
          store::FileRecord r;
          r.path = path;
          r.kind = kind;
          r.language = language;
          r.size = size;
          w.add_file(r);
        };
        add("a.cpp", core::FileKind::structured, core::Language::cpp, 10);
        add("b.cpp", core::FileKind::structured, core::Language::cpp, 10);
        add("notes.txt", core::FileKind::text, core::Language::none, 10);
        add("big.c", core::FileKind::too_large, core::Language::c, 3 * 1024 * 1024 / 2);
        add("x.png", core::FileKind::binary, core::Language::none, 10);
        add("y.png", core::FileKind::binary, core::Language::none, 10);
        return w.finish();
      },
      1s);
  const auto snapshot = store.snapshot();
  index::IndexReport report;
  report.ok = true;
  report.from_git = true;
  report.files = 6;
  report.changed = 6;
  const std::string text = status({"/w/r", "/c/s", snapshot.get(), &report, 1});
  EXPECT_EQ(text,
            "root: /w/r\n"
            "store: /c/s, generation 1, 1 segment\n"
            "files: 6: 1 text, 2 structured, 2 binary, 1 too large\n"
            "languages: c 1, cpp 2\n"
            "refresh: 6 files in the set, 6 indexed, 0 removed, listed by git\n"
            "left out, binary:\n"
            "  x.png\n"
            "  ... 1 more\n"
            "searched as text, too large to parse:\n"
            "  big.c (1.5 MiB)\n");
  // A build that waited for another's says who did the work (Dannan, after an upgrade).
  report.changed = 0;
  report.built_elsewhere = 6;
  EXPECT_NE(status({"/w/r", "/c/s", snapshot.get(), &report, 1})
                .find("refresh: 6 files in the set, 0 indexed (6 by another process meanwhile), 0 removed, listed by git\n"),
            std::string::npos);
}

// The structure held: the definitions and the uses of names in live files, a replaced file's not
// counted.
TEST(Status, CountsTheLiveStructure) {
  test::FakeFiles files;
  store::Store store(files, "/c/s", "/w/r");
  const auto file = [](std::string_view path) {
    store::FileRecord r;
    r.path = path;
    r.kind = core::FileKind::structured;
    r.language = core::Language::cpp;
    return r;
  };
  const auto symbol = [](std::string name) {
    core::Symbol s;
    s.name = name;
    s.qualified = name;
    s.span = {1, 1};
    return s;
  };
  const auto use = [](std::string name, core::OccurrenceRole role) {
    core::Occurrence o;
    o.name = name;
    o.line = 1;
    o.role = role;
    return o;
  };
  store.publish(
      [&](const store::Snapshot&) -> std::optional<std::string> {
        store::SegmentWriter w;
        w.add_file(file("a.cpp"), {}, {symbol("f"), symbol("g")},
                   {use("x", core::OccurrenceRole::reference), use("y", core::OccurrenceRole::reference), use("h", core::OccurrenceRole::call)});
        w.add_file(file("b.cpp"), {}, {symbol("k")}, {use("z", core::OccurrenceRole::call)});
        return w.finish();
      },
      1s);
  store.publish(
      [&](const store::Snapshot&) -> std::optional<std::string> {
        store::SegmentWriter w;
        w.add_file(file("b.cpp"));
        return w.finish();
      },
      1s);
  const auto snapshot = store.snapshot();
  const std::string text = status({"/w/r", "/c/s", snapshot.get(), nullptr, 1});
  EXPECT_NE(text.find("\nstructure: 2 definitions, 3 uses of names (1 call)\n"), std::string::npos) << text;
}

TEST(Status, AFailedRefreshSaysWhy) {
  test::FakeFiles files;
  store::Store store(files, "/c/s", "/w/r");
  const auto snapshot = store.snapshot();
  index::IndexReport report;
  report.error = "too many files";
  const std::string text = status({"/w/r", "/c/s", snapshot.get(), &report});
  EXPECT_NE(text.find("refresh failed: too many files\n"), std::string::npos) << text;
  EXPECT_NE(text.find("files: 0\n"), std::string::npos) << text;
}

}  // namespace
}  // namespace argus::query

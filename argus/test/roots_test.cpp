//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/roots.h"

#include <gtest/gtest.h>

#include <map>

namespace argus::mcp {
namespace {

// What each root saw: how often it was opened, refreshed, folded and closed.
struct Seen {
  std::map<std::string, int> opened, refreshed, folded, closed;
  std::vector<std::string> closing;
  bool failing = false;

  Roots::Opener opener() {
    return [this](const std::string& root) {
      ++opened[root];
      return Roots::Root{[this, root](std::string& error) -> std::optional<Indexed> {
                           ++refreshed[root];
                           if (failing) {
                             error = "cannot write " + root;
                             return std::nullopt;
                           }
                           return Indexed{root, nullptr, "", "main 1234567", false};
                         },
                         [this, root] { ++folded[root]; },
                         [this, root] {
                           ++closed[root];
                           closing.push_back(root);
                         }};
    };
  }
};

TEST(Roots, ARootIsOpenedOnceAndRefreshedOnEachCall) {
  Seen seen;
  Roots roots(seen.opener(), 4);
  std::string error;
  for (int i = 0; i < 3; ++i) {
    const auto got = roots.refresh("/w/a", error);
    ASSERT_TRUE(got) << error;
    EXPECT_EQ(got->root, "/w/a");
  }
  EXPECT_EQ(seen.opened["/w/a"], 1);
  EXPECT_EQ(seen.refreshed["/w/a"], 3);
  EXPECT_EQ(seen.closed["/w/a"], 0);
}

TEST(Roots, AtMostTheBoundAreOpenTheLeastRecentlyUsedClosedFirst) {
  Seen seen;
  Roots roots(seen.opener(), 2);
  std::string error;
  roots.refresh("/w/a", error);
  roots.refresh("/w/b", error);
  roots.refresh("/w/a", error);
  roots.refresh("/w/c", error);
  EXPECT_EQ(roots.held(), (std::vector<std::string>{"/w/c", "/w/a"}));
  EXPECT_EQ(seen.closing, (std::vector<std::string>{"/w/b"}));
  roots.refresh("/w/b", error);
  EXPECT_EQ(seen.opened["/w/b"], 2);
  EXPECT_EQ(seen.closing, (std::vector<std::string>{"/w/b", "/w/a"}));
}

TEST(Roots, WhatIsOpenIsClosedWhenItGoes) {
  Seen seen;
  {
    Roots roots(seen.opener(), 4);
    std::string error;
    roots.refresh("/w/a", error);
    roots.refresh("/w/b", error);
  }
  EXPECT_EQ(seen.closing, (std::vector<std::string>{"/w/a", "/w/b"}));
}

TEST(Roots, AFailedRefreshSaysWhy) {
  Seen seen;
  seen.failing = true;
  Roots roots(seen.opener(), 4);
  std::string error;
  EXPECT_FALSE(roots.refresh("/w/a", error));
  EXPECT_EQ(error, "cannot write /w/a");
}

TEST(Roots, AnAnswerFoldsTheRootItCameFromOnce) {
  Seen seen;
  Roots roots(seen.opener(), 4);
  roots.after_answer();
  std::string error;
  roots.refresh("/w/a", error);
  roots.refresh("/w/b", error);
  roots.after_answer();
  roots.after_answer();
  EXPECT_EQ(seen.folded["/w/a"], 0);
  EXPECT_EQ(seen.folded["/w/b"], 1);
}

}  // namespace
}  // namespace argus::mcp

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The roots other than the session's that a server has answered from, each held open between
// calls so that its next refresh reads only what changed: at most `keep` of them, the least
// recently used closed first. No process and no thread of its own: a root is refreshed on its call.
//
// Thread safety: none; the serving thread alone. Waits: only as long as the refresh it is given.

#include <cstddef>
#include <functional>
#include <list>
#include <optional>
#include <string>
#include <vector>

#include "argus/mcp/tools.h"

namespace argus::mcp {

class Roots {
 public:
  // An open root: its refresh, the fold that follows an answer from it, and its closing.
  struct Root {
    Refresh refresh;
    std::function<void()> fold;
    std::function<void()> close;
  };
  using Opener = std::function<Root(const std::string& root)>;

  Roots(Opener open, std::size_t keep) : _open(std::move(open)), _keep(keep) {}
  Roots(const Roots&) = delete;
  Roots& operator=(const Roots&) = delete;
  // Closes every root still open, the least recently used first.
  ~Roots();

  // Opens `root` if it is not open, closing the least recently used beyond the bound, and refreshes it.
  std::optional<Indexed> refresh(const std::string& root, std::string& error);
  // After an answer: folds the root last refreshed, once.
  void after_answer();
  // The roots open, the most recently used first.
  std::vector<std::string> held() const;

 private:
  Opener _open;
  std::size_t _keep;
  std::list<std::pair<std::string, Root>> _roots;  // the most recently used first
  bool _unfolded = false;
};

}  // namespace argus::mcp

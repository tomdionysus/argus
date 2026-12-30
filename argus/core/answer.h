//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// An answer under a token budget. Lines are added until the next would pass the budget; after
// that the answer counts what it left out, and ends with one line saying how many more there
// are and how to narrow the query.

#include <cstddef>
#include <string>
#include <string_view>

#include "argus/core/model.h"

namespace argus::core {

inline constexpr std::size_t default_budget = 800;
inline constexpr std::size_t max_budget = 20000;

class Answer {
 public:
  explicit Answer(std::size_t budget_tokens);

  // Adds a line; false if it did not fit, in which case the `results` it carries are counted as
  // omitted (a heading or a context line carries none), under where their file stands.
  bool line(std::string_view text, std::size_t results = 1, Origin origin = Origin::own);
  // Adds a line however full the answer is: headings and the closing note.
  void force(std::string_view text);
  // Counts `count` results left out without trying to add them.
  void omit(std::size_t count, Origin origin = Origin::own);
  bool full() const { return _full; }
  std::size_t omitted() const { return _omitted[0] + _omitted[1] + _omitted[2]; }

  // The text, with the note on what was left out, if anything was: how many, how many of them
  // stand in tests and in vendored code, and `narrow`.
  std::string finish(std::string_view narrow) const;

 private:
  std::size_t _limit;
  std::string _text;
  std::size_t _omitted[3] = {0, 0, 0};  // by Origin
  bool _full = false;
};

}  // namespace argus::core

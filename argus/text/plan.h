//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The trigram planner, after Russ Cox's account of Google Code Search: a parsed pattern becomes a
// query over the trigram index that every file holding a match satisfies. The query may admit
// files that hold no match (the matcher then reads them and finds none) but never leaves out one
// that does. Trigrams are folded, so case-sensitive and insensitive patterns plan alike.
//
// For each part of the pattern the planner knows whether it can match the empty string, the set
// of strings it matches exactly when that set is small, or else sets of prefixes and suffixes its
// matches start and end with; joining parts adds the trigrams that span the join.

#include <cstdint>
#include <string>
#include <vector>

#include "argus/text/regex.h"

namespace argus::text {

struct TrigramQuery {
  enum class Op : std::uint8_t { all, none, all_of, any_of };
  Op op = Op::all;                      // all: every text file; none: no file
  std::vector<std::uint32_t> trigrams;  // all_of and any_of: ascending, each once
  std::vector<TrigramQuery> subs;       // combined with the trigrams by op
  bool operator==(const TrigramQuery&) const = default;
};

TrigramQuery plan(const Regex& regex);

// Whether a text holding these trigrams (ascending, as trigrams() gives them) satisfies the query.
bool accepts(const TrigramQuery& query, const std::vector<std::uint32_t>& trigrams);

// all, none, a trigram as its bytes ("abc", \xHH for what does not print), and(...), or(...).
std::string describe(const TrigramQuery& query);

}  // namespace argus::text

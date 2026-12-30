//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Trigrams for the full-text index, after Russ Cox's account of Google Code Search. A trigram is
// three consecutive bytes, ASCII case-folded, packed as (b0 << 16) | (b1 << 8) | b2. Folding lets
// one index serve case-sensitive and insensitive search alike; the matcher confirms every hit.
// Trigrams that hold a line break are left out: grep matches within a line.

#include <cstdint>
#include <string_view>
#include <vector>

namespace argus::text {

inline constexpr std::uint32_t trigram_limit = 1u << 24;

std::uint32_t trigram(char a, char b, char c);

// The distinct trigrams of `bytes`, ascending.
std::vector<std::uint32_t> trigrams(std::string_view bytes);

}  // namespace argus::text

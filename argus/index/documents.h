//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// A file's text as documents for search by words (the design's "find, by words"). Each line's
// terms go to the innermost definition holding it, a definition's comment above it (its doc span)
// counting as its own; a namespace or a module is not a document, and what no definition holds is
// the file's own text. A term counts once each time it is written in a body, 3 times in the
// comment above, 8 times for being in the definition's own name and twice for being in the scopes
// its qualified name gives; the file's own text gets 8 for its name without the extension and 2
// for each directory's. Comments, strings and code are read alike, by the bytes.

#include <string_view>
#include <vector>

#include "argus/core/model.h"

namespace argus::index {

inline constexpr std::uint32_t kBodyWeight = 1;
inline constexpr std::uint32_t kCommentWeight = 3;
inline constexpr std::uint32_t kNameWeight = 8;
inline constexpr std::uint32_t kScopeWeight = 2;

// The terms of `bytes`, the text of the file at `path` (relative, '/'-separated), whose
// definitions are `symbols` as the parser gave them; by term, then symbol, the file's own text
// (-1) last; each pair once.
std::vector<core::TermCount> term_counts(std::string_view path, std::string_view bytes, const std::vector<core::Symbol>& symbols);

}  // namespace argus::index

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Small pure functions over bytes and text: the content hash, binary detection, line handling
// and case folding. ASCII case folding only: identifiers and the patterns agents search for
// are overwhelmingly ASCII, and a folded byte never changes a UTF-8 sequence.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace argus::core {

// A 64-bit content hash for change detection, not for security.
std::uint64_t content_hash(std::string_view bytes);

// True when the first block of the file (8 KiB) holds a NUL byte, as git and rg decide it. Text
// that is not UTF-8 is still text.
bool looks_binary(std::string_view bytes);
// True when the bytes are UTF-8 (no overlong forms or surrogates); with allow_truncated_tail, a
// sequence cut by their end is not counted against them.
bool valid_utf8(std::string_view bytes, bool allow_truncated_tail);

char fold(char c);
std::string folded(std::string_view text);
std::string_view trim(std::string_view text);

// The byte offsets at which each line starts; line n (1-based) starts at starts[n - 1].
std::vector<std::uint32_t> line_starts(std::string_view text);
// Line n (1-based) of text without its line break, given its line_starts.
std::string_view line_at(std::string_view text, const std::vector<std::uint32_t>& starts, std::uint32_t line);

// At most `limit` bytes of text, cut at a character's boundary, with `more` appended when cut.
// The result is UTF-8 whatever the text holds: a byte outside a valid sequence is shown as \xNN.
std::string clip(std::string_view text, std::size_t limit, std::string_view more = "...");

// Estimated tokens: bytes divided by four, rounded up.
inline std::size_t estimate_tokens(std::size_t bytes) { return (bytes + 3) / 4; }

// Identifier-like words: runs of letters, digits and underscores starting with a letter or
// underscore, at least two bytes long.
void words(std::string_view text, std::vector<std::string_view>& out);

}  // namespace argus::core

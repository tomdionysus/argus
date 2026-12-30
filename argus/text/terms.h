//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Terms for search by words. A word is a run of letters, a byte of a multi-byte character counting
// as one; it is split at `_`, at digits (which are dropped), where lower case meets upper
// (`fooBar`) and where a run of capitals meets a capitalised word (`HTTPServer`), and its ASCII is
// lowered. A piece under 2 bytes or over 32 is dropped, and so is a stop word: an English function
// word, or a keyword that is never what a search is about. What is left is stemmed, so that
// `caches`, `cached`, `caching` and `cache` are one term. Text and query are made into terms the
// same way, so the stemmer has only to be consistent, not right.

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace argus::text {

inline constexpr std::size_t min_term = 2;
inline constexpr std::size_t max_term = 32;

// Whether a lowered word is left out of the terms.
bool stop_word(std::string_view word);

// Whether every piece of `text` is kept as a term: none is a stop word, too short or too long.
bool every_piece_a_term(std::string_view text);

// A lowered ASCII word without its plural or verb ending. `ies` and `ied` become `y` in a word of
// five letters or more; `es` comes
// off after s, x, z, ch and sh; `ing`, and `ed` not after an `e`, come off; each only where three
// letters with a vowel (y counts) remain, and a final consonant doubled before `ing` or `ed`,
// other than l, s or z, is then undoubled. Otherwise an `s` not after s, u or i comes off where
// two letters remain. Last, a final `e` is dropped where three letters remain. A word with a byte
// outside ASCII is returned as it is.
std::string stem(std::string_view word);

// Calls `visit` with each term of `text`, in order, as often as it is written. The view is good
// for the call only.
void for_each_term(std::string_view text, const std::function<void(std::string_view)>& visit);

// The same, as a list.
std::vector<std::string> terms(std::string_view text);

}  // namespace argus::text

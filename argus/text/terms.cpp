//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/terms.h"

#include <algorithm>
#include <iterator>
#include <optional>

namespace argus::text {

namespace {

// English function words, then the keywords that name nothing. In byte order, for the search.
constexpr std::string_view kStopWords[] = {
    "about",  "all",   "also",    "an",     "and",       "any",     "are",      "as",    "at",       "auto",    "be",        "been", "bool",   "but",
    "by",     "can",   "char",    "const",  "constexpr", "def",     "did",      "do",    "does",     "each",    "elif",      "else", "endif",  "esac",
    "extern", "false", "fi",      "fn",     "for",       "from",    "had",      "has",   "have",     "he",      "here",      "how",  "if",     "ifdef",
    "ifndef", "impl",  "in",      "inline", "int",       "into",    "is",       "it",    "its",      "let",     "may",       "must", "mut",    "namespace",
    "no",     "not",   "nullptr", "of",     "on",        "only",    "or",       "out",   "over",     "private", "protected", "pub",  "public", "return",
    "self",   "she",   "should",  "sizeof", "so",        "static",  "std",      "such",  "than",     "that",    "the",       "then", "there",  "these",
    "they",   "this",  "those",   "to",     "true",      "typedef", "typename", "under", "unsigned", "up",      "using",     "var",  "void",   "was",
    "we",     "were",  "what",    "when",   "where",     "which",   "who",      "why",   "will",     "with",    "would",     "you",
};
static_assert(std::is_sorted(std::begin(kStopWords), std::end(kStopWords)));

bool lower(char c) { return c >= 'a' && c <= 'z'; }
bool upper(char c) { return c >= 'A' && c <= 'Z'; }
bool beyond_ascii(char c) { return static_cast<unsigned char>(c) >= 0x80; }
bool letter(char c) { return lower(c) || upper(c) || beyond_ascii(c); }
bool vowel(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y'; }

// Whether `stem` may stand once an ending is off: three letters, one a vowel.
bool stands(std::string_view stem) { return stem.size() >= 3 && std::any_of(stem.begin(), stem.end(), vowel); }

}  // namespace

bool stop_word(std::string_view word) { return std::binary_search(std::begin(kStopWords), std::end(kStopWords), word); }

std::string stem(std::string_view word) {
  std::string out(word);
  if (std::any_of(out.begin(), out.end(), beyond_ascii)) return out;
  const auto ends = [&](std::string_view suffix) { return out.size() > suffix.size() && std::string_view(out).ends_with(suffix); };
  const auto cut = [&](std::size_t n) { return std::string_view(out).substr(0, out.size() - n); };
  bool verb = false;
  if ((ends("ies") || ends("ied")) && out.size() >= 5) {
    out.resize(out.size() - 3);
    out += 'y';
  } else if (ends("es") && stands(cut(2)) &&
             (cut(2).ends_with("s") || cut(2).ends_with("x") || cut(2).ends_with("z") || cut(2).ends_with("ch") || cut(2).ends_with("sh"))) {
    out.resize(out.size() - 2);
  } else if (ends("ing") && stands(cut(3))) {
    out.resize(out.size() - 3);
    verb = true;
  } else if (ends("ed") && !cut(2).ends_with("e") && stands(cut(2))) {
    out.resize(out.size() - 2);
    verb = true;
  } else if (ends("s") && out.size() >= 3) {
    const char before = out[out.size() - 2];
    if (before != 's' && before != 'u' && before != 'i') out.pop_back();
  }
  if (verb && out.size() >= 2) {
    const char last = out.back();
    if (last == out[out.size() - 2] && !vowel(last) && last != 'l' && last != 's' && last != 'z') out.pop_back();
  }
  if (out.size() >= 4 && out.back() == 'e') out.pop_back();
  return out;
}

namespace {

// Each run of letters in `text`, split where case changes, as it stands.
void for_each_piece(std::string_view text, const std::function<void(std::string_view)>& emit) {
  for (std::size_t at = 0; at < text.size();) {
    if (!letter(text[at])) {
      ++at;
      continue;
    }
    // A piece ends where the letters do, where lower case meets upper, and before the last
    // capital of a run that a lower-case letter follows.
    std::size_t end = at + 1;
    for (; end < text.size() && letter(text[end]); ++end) {
      const char before = text[end - 1];
      const char here = text[end];
      if (upper(here) && !upper(before)) break;
      if (upper(here) && upper(before) && end + 1 < text.size() && lower(text[end + 1])) break;
    }
    emit(text.substr(at, end - at));
    at = end;
  }
}

// The piece lowered, or nothing when it is no term.
std::optional<std::string> kept(std::string_view raw) {
  if (raw.size() < min_term || raw.size() > max_term) return std::nullopt;
  std::string piece(raw);
  for (char& c : piece) {
    if (upper(c)) c = static_cast<char>(c - 'A' + 'a');
  }
  if (stop_word(piece)) return std::nullopt;
  piece = stem(piece);
  if (piece.size() < min_term) return std::nullopt;
  return piece;
}

}  // namespace

void for_each_term(std::string_view text, const std::function<void(std::string_view)>& visit) {
  for_each_piece(text, [&](std::string_view raw) {
    if (const auto piece = kept(raw)) visit(*piece);
  });
}

bool every_piece_a_term(std::string_view text) {
  bool every = true;
  for_each_piece(text, [&](std::string_view raw) { every = every && kept(raw).has_value(); });
  return every;
}

std::vector<std::string> terms(std::string_view text) {
  std::vector<std::string> out;
  for_each_term(text, [&](std::string_view term) { out.emplace_back(term); });
  return out;
}

}  // namespace argus::text

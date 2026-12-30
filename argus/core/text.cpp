//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/core/text.h"

#include <algorithm>
#include <cstring>

namespace argus::core {

namespace {

constexpr std::uint64_t kP1 = 0x9E3779B185EBCA87ull;
constexpr std::uint64_t kP2 = 0xC2B2AE3D27D4EB4Full;

// GCC and Clang both have a 128-bit integer; __extension__ keeps -Wpedantic quiet about it.
__extension__ typedef unsigned __int128 Wide;

std::uint64_t mix(std::uint64_t a, std::uint64_t b) {
  const Wide product = static_cast<Wide>(a ^ kP1) * (b ^ kP2);
  return static_cast<std::uint64_t>(product) ^ static_cast<std::uint64_t>(product >> 64);
}

std::uint64_t load(const char* p, std::size_t n) {
  std::uint64_t v = 0;
  std::memcpy(&v, p, n);
  return v;
}

bool is_word_start(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool is_word(char c) { return is_word_start(c) || (c >= '0' && c <= '9'); }

}  // namespace

std::uint64_t content_hash(std::string_view bytes) {
  std::uint64_t h = mix(bytes.size(), kP1);
  std::size_t i = 0;
  for (; i + 16 <= bytes.size(); i += 16) h = mix(h ^ load(bytes.data() + i, 8), load(bytes.data() + i + 8, 8));
  if (i < bytes.size()) {
    const std::size_t rest = bytes.size() - i;
    const std::uint64_t a = load(bytes.data() + i, rest < 8 ? rest : 8);
    const std::uint64_t b = rest > 8 ? load(bytes.data() + i + 8, rest - 8) : 0;
    h = mix(h ^ a, b ^ rest);
  }
  // Not mix(h, kP2): mix multiplies by (b ^ kP2), which would be zero.
  return mix(h, kP1);
}

namespace {

// The length of the valid UTF-8 sequence that starts at bytes[i] (1 for ASCII), or 0 when none
// does. `cut` is set when the bytes end inside what would otherwise be a valid sequence.
std::size_t sequence_at(std::string_view bytes, std::size_t i, bool& cut) {
  const auto* p = reinterpret_cast<const unsigned char*>(bytes.data());
  const std::size_t n = bytes.size();
  cut = false;
  const unsigned char c = p[i];
  if (c < 0x80) return 1;
  std::size_t length = 0;
  std::uint32_t min = 0;
  if ((c & 0xE0) == 0xC0) {
    length = 2;
    min = 0x80;
  } else if ((c & 0xF0) == 0xE0) {
    length = 3;
    min = 0x800;
  } else if ((c & 0xF8) == 0xF0) {
    length = 4;
    min = 0x10000;
  } else {
    return 0;
  }
  if (i + length > n) {
    for (std::size_t j = i + 1; j < n; ++j) {
      if ((p[j] & 0xC0) != 0x80) return 0;
    }
    cut = true;
    return 0;
  }
  std::uint32_t code = c & (0x7F >> length);
  for (std::size_t j = 1; j < length; ++j) {
    if ((p[i + j] & 0xC0) != 0x80) return 0;
    code = (code << 6) | (p[i + j] & 0x3F);
  }
  if (code < min || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) return 0;
  return length;
}

}  // namespace

bool valid_utf8(std::string_view bytes, bool allow_truncated_tail) {
  std::size_t i = 0;
  while (i < bytes.size()) {
    bool cut = false;
    const std::size_t length = sequence_at(bytes, i, cut);
    if (length == 0) return cut && allow_truncated_tail;
    i += length;
  }
  return true;
}

bool looks_binary(std::string_view bytes) { return bytes.substr(0, 8192).find('\0') != std::string_view::npos; }

char fold(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

std::string folded(std::string_view text) {
  std::string out(text);
  for (auto& c : out) c = fold(c);
  return out;
}

std::string_view trim(std::string_view text) {
  const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
  while (!text.empty() && space(text.front())) text.remove_prefix(1);
  while (!text.empty() && space(text.back())) text.remove_suffix(1);
  return text;
}

std::vector<std::uint32_t> line_starts(std::string_view text) {
  std::vector<std::uint32_t> starts{0};
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\n' && i + 1 < text.size()) starts.push_back(static_cast<std::uint32_t>(i + 1));
  }
  return starts;
}

std::string_view line_at(std::string_view text, const std::vector<std::uint32_t>& starts, std::uint32_t line) {
  if (line == 0 || line > starts.size()) return {};
  const std::size_t begin = starts[line - 1];
  std::size_t end = line < starts.size() ? starts[line] - 1 : text.size();
  if (end > begin && end <= text.size() && end > 0 && text[end - 1] == '\n') --end;
  if (end > begin && text[end - 1] == '\r') --end;
  return text.substr(begin, end - begin);
}

std::string clip(std::string_view text, std::size_t limit, std::string_view more) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(std::min(text.size(), limit) + more.size());
  std::size_t i = 0;
  while (i < text.size()) {
    bool cut = false;
    const std::size_t length = sequence_at(text, i, cut);
    if (i + std::max<std::size_t>(length, 1) > limit) break;
    if (length > 0) {
      out.append(text.substr(i, length));
      i += length;
    } else {
      const auto byte = static_cast<unsigned char>(text[i++]);
      out += "\\x";
      out += kHex[byte >> 4];
      out += kHex[byte & 0xF];
    }
  }
  if (i < text.size()) out += more;
  return out;
}

void words(std::string_view text, std::vector<std::string_view>& out) {
  std::size_t i = 0;
  while (i < text.size()) {
    if (!is_word_start(text[i])) {
      ++i;
      continue;
    }
    const std::size_t begin = i;
    while (i < text.size() && is_word(text[i])) ++i;
    if (i - begin >= 2) out.push_back(text.substr(begin, i - begin));
  }
}

}  // namespace argus::core

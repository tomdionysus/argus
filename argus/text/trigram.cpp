//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/trigram.h"

#include <algorithm>
#include <bit>

#include "argus/core/text.h"

namespace argus::text {

namespace {

// Above this a bitmap of every trigram is cheaper than sorting one entry per byte.
constexpr std::size_t kBitmapAbove = 1 << 20;

}  // namespace

std::uint32_t trigram(char a, char b, char c) {
  return (static_cast<std::uint32_t>(static_cast<unsigned char>(core::fold(a))) << 16) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(core::fold(b))) << 8) | static_cast<std::uint32_t>(static_cast<unsigned char>(core::fold(c)));
}

std::vector<std::uint32_t> trigrams(std::string_view bytes) {
  std::vector<std::uint32_t> out;
  if (bytes.size() < 3) return out;
  if (bytes.size() > kBitmapAbove) {
    std::vector<std::uint64_t> seen(trigram_limit / 64);
    for (std::size_t i = 0; i + 2 < bytes.size(); ++i) {
      if (bytes[i] == '\n' || bytes[i + 1] == '\n' || bytes[i + 2] == '\n') continue;
      const std::uint32_t t = trigram(bytes[i], bytes[i + 1], bytes[i + 2]);
      seen[t >> 6] |= std::uint64_t{1} << (t & 63);
    }
    for (std::size_t word = 0; word < seen.size(); ++word) {
      for (std::uint64_t bits = seen[word]; bits != 0; bits &= bits - 1) {
        out.push_back(static_cast<std::uint32_t>(word * 64 + static_cast<std::size_t>(std::countr_zero(bits))));
      }
    }
    return out;
  }
  out.reserve(bytes.size());
  for (std::size_t i = 0; i + 2 < bytes.size(); ++i) {
    if (bytes[i] == '\n' || bytes[i + 1] == '\n' || bytes[i + 2] == '\n') continue;
    out.push_back(trigram(bytes[i], bytes[i + 1], bytes[i + 2]));
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

}  // namespace argus::text

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The store's fuzz target: segments and manifests. A first byte with its low bit set asks for the
// segment's checksum to be resealed, so that the fuzzer explores the structure behind it.

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "argus/store/probe.h"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (size == 0) return 0;
  const bool reseal = (data[0] & 1) != 0;
  argus::store::probe(std::string_view(reinterpret_cast<const char*>(data) + 1, size - 1), reseal);
  return 0;
}

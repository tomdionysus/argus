//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The outlines' fuzz target: any bytes read as Markdown and as CMake, checking each outline's
// invariants (argus/lang/outline.h).

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "argus/lang/outline.h"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  argus::lang::probe_outlines(std::string_view(reinterpret_cast<const char*>(data), size));
  return 0;
}

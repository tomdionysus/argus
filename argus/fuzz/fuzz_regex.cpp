//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The regular expressions' fuzz target: parse, plan, compile and match, checking that the plan
// never rules out a text holding a match. See argus/text/probe.h for the input's layout.

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "argus/text/probe.h"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  argus::text::probe(std::string_view(reinterpret_cast<const char*>(data), size));
  return 0;
}

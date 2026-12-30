//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The language walks' fuzz target: any bytes read as every structured language, checking each
// structure's invariants (argus/lang/parser.h).

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "argus/lang/parser.h"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  argus::lang::Parser parser;
  argus::lang::probe_structure(parser, std::string_view(reinterpret_cast<const char*>(data), size));
  return 0;
}

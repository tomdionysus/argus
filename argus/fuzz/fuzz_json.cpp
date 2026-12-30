//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The JSON fuzz target: what parses writes as one line, which parses again to the same text.
// The input is also written as a string, which must parse back to valid JSON.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

#include "argus/mcp/json.h"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  using namespace argus::mcp;
  const std::string_view text(reinterpret_cast<const char*>(data), size);
  std::string error;
  if (const auto value = parse_json(text, error)) {
    const std::string once = write_json(*value);
    if (once.find('\n') != std::string::npos) std::abort();
    const auto again = parse_json(once, error);
    if (!again || write_json(*again) != once) std::abort();
  }
  const std::string quoted = write_json(Json::string(std::string(text)));
  if (quoted.find('\n') != std::string::npos) std::abort();
  const auto back = parse_json(quoted, error);
  if (!back || !back->is_string() || write_json(*back) != quoted) std::abort();
  return 0;
}

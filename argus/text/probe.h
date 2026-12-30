//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Runs untrusted bytes through the whole search path, the body of the regular expressions' fuzz
// target and of its deterministic mutation test. The first byte holds the options (bit 0 ignore
// case, bit 1 literal); the pattern runs to the first zero byte and the text follows it. The
// pattern is parsed, planned, compiled and matched against each line of the text; if a line
// matches in a text the plan rules out, the planner is unsound and the probe aborts.

#include <string_view>

namespace argus::text {

// Returns a value derived from everything computed, so that nothing is optimised away.
unsigned long long probe(std::string_view bytes);

}  // namespace argus::text

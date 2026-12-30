//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Reads untrusted bytes as every store format, touching everything the readers hand out: the
// body of the store's fuzz target and of its deterministic mutation test. When `reseal` is set
// the segment's checksum is recomputed first, so that mutations reach the bounds checks behind
// it rather than all stopping at the checksum.

#include <string_view>

namespace argus::store {

// Returns a value derived from everything read, so that nothing is optimised away.
unsigned long long probe(std::string_view bytes, bool reseal);

}  // namespace argus::store

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Which language a file is, from its name and, for a script without an extension, its #! line.
// A .h file is C++ when the repository holds any C++ source and C otherwise; the caller knows
// which and says so.

#include <string_view>

#include "argus/core/model.h"

namespace argus::core {

// True for the extensions that make a repository a C++ one (and its .h files C++).
bool is_cpp_source(std::string_view path);

// The language of `path` (relative or absolute), with `head` the first bytes of the file.
Language classify(std::string_view path, std::string_view head, bool headers_are_cpp);

// Where `path` (relative to the root) stands, by its directories and its name alone, case
// ignored. Vendored: under a directory named third_party, third-party, thirdparty, 3rdparty,
// vendor, vendored or node_modules. A test: under test, tests, testing, __tests__, spec or
// specs, or a file whose name before its first dot is test, tests or conftest, begins test_, or
// ends _test, _tests, _spec or _unittest, or whose name holds .test. or .spec. A vendored
// library's tests are vendored.
Origin origin(std::string_view path);

// True for a directory name, case ignored, that holds vendored code.
bool is_vendored_directory(std::string_view name);

}  // namespace argus::core

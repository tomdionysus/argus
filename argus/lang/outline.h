//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The outlines of the structured formats, read by hand: both are simple, and a grammar for
// either would be more code than its reader. Each reads any bytes in one pass, bounded by
// max_nesting and max_signature.

#include <string_view>

#include "argus/core/model.h"

namespace argus::lang {

// Markdown's ATX and setext headings, each a section running to the next heading of its level or
// higher, less trailing blank lines, nested by level. Front matter and fenced code hold none.
core::Structure markdown_outline(std::string_view source);

// CMake's functions and macros (to their end), its targets (add_library, add_executable,
// add_custom_target) and its options. Commands are named regardless of case.
core::Structure cmake_outline(std::string_view source);

// Parses arbitrary bytes as both and aborts if an outline breaks its invariants: spans within the
// text and in order, each symbol after and within its parent. Returns the symbols found. For the
// fuzz target and its test.
unsigned long long probe_outlines(std::string_view bytes);

}  // namespace argus::lang

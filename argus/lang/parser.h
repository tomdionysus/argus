//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The structure of a source file, read with tree-sitter (Markdown and CMake by hand, in
// outline.h): its definitions, each with its kind,
// qualified name, one-line signature, line span and enclosing symbol. Domain code: it holds a
// parser and touches nothing outside the process.

#include <cstddef>
#include <string_view>

#include "argus/core/model.h"

struct TSParser;

namespace argus::lang {

// Bounds: definitions nested deeper than this are not read, and a signature is cut at this many
// bytes.
inline constexpr std::size_t max_nesting = 256;
inline constexpr std::size_t max_signature = 200;

// Thread safety: one caller at a time; a worker that parses in parallel holds its own.
class Parser {
 public:
  Parser();
  ~Parser();
  Parser(const Parser&) = delete;
  Parser& operator=(const Parser&) = delete;

  // The structure of `source`. A language with no grammar, or code that cannot be read at all,
  // gives none; code broken in places gives what can be read around the breaks.
  core::Structure parse(core::Language language, std::string_view source);

 private:
  TSParser* _parser;
};

// Parses arbitrary bytes as every structured language and aborts if a structure breaks its
// invariants: spans within the text, signatures within their bound, each symbol after and within
// its parent, each occurrence on a line of the text and inside a symbol that exists, each relation
// on a line of the text, named, and inside the symbol it is from. Returns the symbols, occurrences
// and relations found. For the fuzz target and its test.
unsigned long long probe_structure(Parser& parser, std::string_view bytes);

}  // namespace argus::lang

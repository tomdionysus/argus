//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The answer to `map`. For a file, its outline: each definition with its line span and its
// signature, indented under what encloses it, in the order of the source; a file without an
// outline says what it is. Over its budget the outline keeps as many levels of nesting as fit,
// so the shape of the file survives the cut, and counts the rest.
//
// For a directory, or the project (an empty path), its tree: its files by language, then each
// subdirectory with its file count and each file with its language and symbol count, both with
// their principal symbols, the outermost definitions the most live files use. Over its budget
// the tree gives up its deepest files first, then the rest of its files, then its deepest
// directories.

#include <cstddef>
#include <string>

#include "argus/core/answer.h"
#include "argus/port/files.h"
#include "argus/store/store.h"

namespace argus::query {

struct MapRequest {
  std::string path{};  // relative to the root; empty for the project
  std::size_t budget = core::default_budget;
};

struct MapOutcome {
  bool ok = false;
  std::string error;  // why the path could not be mapped
  std::string text;
  std::size_t symbols = 0;  // in the file or under the directory, shown or not
};

// The root's LLMS.yaml is read through files when the project or a directory is mapped.
MapOutcome map(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const MapRequest& request);

}  // namespace argus::query

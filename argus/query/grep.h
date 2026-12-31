//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The answer to `grep`: a regular expression or a literal over every text file of the root, the
// files read being those the trigram index admits. Matches are grouped by file, in path order,
// each with its line number; context lines are marked with '-' rather than ':', and runs of them
// that do not meet are parted by "--". The answer is cut at its budget and counts what it left
// out.
//
// A file is read as it is on disk when the query runs, so a match is never stale; the index only
// chooses which files to read. Binary files are never searched.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "argus/core/answer.h"
#include "argus/core/model.h"
#include "argus/port/files.h"
#include "argus/store/store.h"

namespace argus::query {

inline constexpr std::size_t max_shown_line = 240;  // bytes of a line shown; longer is cut
inline constexpr std::size_t max_context = 20;
inline constexpr std::size_t max_label = 40;  // bytes of a hit's enclosing definition shown
// As much of a file over the parse bound as the indexer reads, and so as much as is searched.
inline constexpr std::size_t max_searched_bytes = 64 << 20;

struct GrepRequest {
  std::string pattern{};
  bool ignore_case = false;
  bool literal = false;
  // Any of: a path relative to the root, naming a file or a whole directory, or a glob where * and
  // ? stay within a directory and ** crosses them.
  std::vector<std::string> paths{};
  std::vector<core::Language> languages{};  // any of
  std::size_t context = 0;                  // lines before and after each match
  std::optional<std::size_t> before{};      // lines before each match, in place of context
  std::optional<std::size_t> after{};       // lines after each match, in place of context
  std::size_t budget = core::default_budget;
};

struct GrepOutcome {
  bool ok = false;
  std::string error;  // why the search could not run
  std::string text;
  std::size_t matches = 0;   // lines matched, shown or not
  std::size_t files = 0;     // files with a match
  std::size_t searched = 0;  // files read
  bool fallback = false;     // nothing matched as written, so the pattern was read more widely
};

GrepOutcome grep(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const GrepRequest& request);

// The innermost definition holding a line, by its qualified name less its namespaces, cut to a
// column's width; empty when none does. A definition holds the lines after its first, which shows
// it already, and a namespace labels nothing. With `own_line` its first line counts too, for an
// answer that does not show the line.
std::string enclosing_label(const std::vector<core::Symbol>& symbols, std::uint32_t line, bool own_line = false);

// Whether a path relative to the root passes one path filter of GrepRequest.
bool path_matches(std::string_view filter, std::string_view path);

// For an answer that found nothing: `; no file matches a, b` for the filters no live file passes,
// so that a wrong path is not taken for an absent name; empty when every filter matches a file.
std::string unmatched_paths(const store::Snapshot& snapshot, const std::vector<std::string>& paths);

// A path or glob as given on the command line in `cwd`, as a filter relative to `root` ("" for the
// whole root), or nothing if it lies outside the root. `.` and `..` are resolved; a glob's
// directories are taken from where it was given.
std::optional<std::string> relative_filter(std::string_view root, std::string_view cwd, std::string_view argument);

}  // namespace argus::query

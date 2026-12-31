//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// refs: the uses of a name, or only its calls, grouped by file, each line labelled with the
// definition it is in. Each use is judged against the definitions the target names (resolve.h):
// the answer lists the uses resolved to the target, then those through a base of its type, then
// those matched by name only, and counts the uses of other definitions of the name, which it
// leaves out, so the answer is never more certain than it is. In each group the project's own
// code comes first, then its tests, then vendored code. The other kinds answer from the same
// index: what a name's definitions call, the types naming it as a base or an interface, and the
// files whose includes or imports resolve to a path.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "argus/core/answer.h"
#include "argus/port/files.h"
#include "argus/query/find.h"
#include "argus/query/resolve.h"
#include "argus/store/store.h"

namespace argus::query {

enum class RefsKind {
  uses,             // every use of the name
  callers,          // only the calls
  callees,          // what the target's definitions call, rather than its uses
  implementations,  // the types naming the target as a base or an interface they implement
  includes,         // the files whose includes or imports resolve to the target, a path
};

struct RefsRequest {
  std::string target;  // a name, or a scoped one (`Session::open`, `a.b`), whose last part is matched; a path for includes
  RefsKind kind = RefsKind::uses;
  std::vector<std::string> paths{};
  std::size_t budget = core::default_budget;
};

struct RefsOutcome {
  bool ok = false;
  std::string error;
  std::string text;
  std::size_t hits = 0;
  bool name_only = false;  // some uses were matched by name only
};

// Whether an include or import written `target` in the file at `from` (of `language`) can name the
// file at `path`, both relative to the root, as the language looks for it: beside the including
// file, then as a path from any directory of the tree (an include path, a source root, a
// package's parent). A package's own modules and a build's search paths are not known, so a bare
// specifier in JavaScript, `~` and absolute paths name no file.
bool include_resolves(core::Language language, std::string_view from, core::RelationKind kind, std::string_view target, std::string_view path);

// The given lines of `bytes`, by number, without their indent or line ending; `wanted` ascends.
std::vector<std::string_view> lines_at(std::string_view bytes, const std::vector<std::uint32_t>& wanted);

// One name a definition calls, with the lines it is called on and whose the calls are: the place
// and qualified name of the one definition they resolve to, else the candidates matched by name,
// else that the index defines nothing of the name.
// Whose a call is when its name has no definition in the index.
inline constexpr std::string_view kNotDefined = "not defined in the index";

struct CalleeRow {
  std::string callee;
  std::string place;
  std::vector<std::uint32_t> lines;
};

// What `d` calls within its span, by the first line of each; `names` is how many names that is.
std::vector<CalleeRow> callee_rows(const store::Snapshot& snapshot, Resolver& resolver, const Definition& d, std::size_t& names);

// A type naming the target as a base or an interface.
struct Implementation {
  core::Origin origin = core::Origin::own;
  std::string_view path;
  std::uint32_t line = 0;
  std::string_view qualified;
  std::string_view signature;
};

// The types whose bases, as written, can name `target` (whose last part is `name`), in the files
// passing `paths`: own code, then tests, then vendored code, each by path and line.
std::vector<Implementation> implementations_of(const store::Snapshot& snapshot, std::string_view target, std::string_view name,
                                               const std::vector<std::string>& paths);

// Reads the files holding the hits through `files`, under `root`.
RefsOutcome refs(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const RefsRequest& request);

}  // namespace argus::query

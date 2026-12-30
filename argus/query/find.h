//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The answer to `find`: where a name is defined, and the files it names. A name matches whole
// names first, ignoring ASCII case; with none, the names that begin with it; with none of those
// either, the names that hold its letters in order. A trailing * asks for the beginning outright.
// A scope (`Session::open`, `pkg.mod.f`) keeps the definitions whose qualified name ends with it.
// Definitions are grouped by file, each with its line span and signature; the files follow.

#include <cstddef>
#include <string>
#include <vector>

#include "argus/core/answer.h"
#include "argus/core/model.h"
#include "argus/store/store.h"

namespace argus::query {

struct FindRequest {
  std::string name{};
  std::string about{};                      // words to rank the definitions by, in place of a name
  std::vector<core::SymbolKind> kinds{};    // any of
  std::vector<core::Language> languages{};  // any of
  std::vector<std::string> paths{};         // any of, as GrepRequest::paths
  std::size_t budget = core::default_budget;
};

struct FindOutcome {
  bool ok = false;
  std::string error;  // why the question could not be asked
  std::string text;
  std::size_t definitions = 0;  // found, shown or not
  std::size_t files = 0;        // found, shown or not
  bool fallback = false;        // a name missed, answered with those beginning with it or close to it
};

FindOutcome find(const store::Snapshot& snapshot, const FindRequest& request);

struct Definition {
  const store::Snapshot::Located* file = nullptr;
  store::SymbolRecord symbol;
};

// The last part of a scoped name: what follows its last `::` or `.`.
std::string_view last_part(std::string_view name);

// The live definitions whose name is `name`'s last part, ignoring ASCII case, narrowed by its
// scope as find's are, in no order.
std::vector<Definition> definitions_named(const store::Snapshot& snapshot, std::string_view name);

}  // namespace argus::query

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// brief: one definition in one answer, as an agent wants it before changing the definition. Its
// places, signature and comment; who calls it (or uses it), judged as refs judges and counted
// apart from the tests; what it calls; what it overrides and what overrides it, or what
// implements it; and the tests that call it. No source lines: refs and show give those. Each
// section has a share of the budget, so that none crowds out another.

#include <cstddef>
#include <string>
#include <vector>

#include "argus/core/answer.h"
#include "argus/port/files.h"
#include "argus/store/store.h"

namespace argus::query {

struct BriefRequest {
  std::string name;                  // a name, or a scoped one (`Session::open`, `a.b`)
  std::vector<std::string> paths{};  // narrows the definitions the name gives, as find's do
  std::size_t budget = core::default_budget;
};

struct BriefOutcome {
  bool ok = false;
  std::string error;
  std::string text;
  std::size_t definitions = 0;  // the definitions the name gave, by qualified name: briefed when it is one
  bool name_only = false;       // some uses were matched by name only
};

// Reads the comment of the definition through `files`, under `root`; it waits only on that read.
BriefOutcome brief(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const BriefRequest& request);

}  // namespace argus::query

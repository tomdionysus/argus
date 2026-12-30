//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "argus/core/answer.h"
#include "argus/port/files.h"
#include "argus/store/store.h"

namespace argus::query {

// What to show: a definition's name (`open`, `Session::open`), or a line span of an indexed file
// (`path:line`, `path:first-last`, relative to the root).
struct ShowRequest {
  std::string target;
  std::vector<std::string> paths{};  // narrows a name's definitions, as find's do
  std::size_t budget = core::default_budget;
};

struct ShowOutcome {
  bool ok = false;
  std::string error;
  std::string text;
  std::size_t shown = 0;  // definitions or spans shown in whole or in part
};

struct LineSpan {
  std::string path;
  std::uint32_t first = 0;
  std::uint32_t last = 0;
};

// `path:line` or `path:first-last`; a name such as `Session::open` is not a span.
std::optional<LineSpan> parse_span(std::string_view target);

// Reads the files it shows through `files`, under `root`; it waits only on those reads.
ShowOutcome show(port::Files& files, const std::string& root, const store::Snapshot& snapshot, const ShowRequest& request);

}  // namespace argus::query

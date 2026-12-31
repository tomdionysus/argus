//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The root a call names, other than the session's: a tree named in the configuration, or a path
// that goes to the top of its git work tree. Every such root must lie inside a prefix the
// configuration allows, links resolved first; with no `allow:`, only inside the session's own
// root. And the HEAD a root's answers are read at, so that an answer from another tree says so.
//
// Thread safety: none; one caller at a time. Waits: none beyond the files' reads.

#include <optional>
#include <string>
#include <string_view>

#include "argus/index/config.h"
#include "argus/port/files.h"

namespace argus::index {

// The root `requested` names, absolute and with its links resolved: a name in `config.trees`, or
// a path, absolute or from `cwd`. Nothing, with the reason in error, when the path is missing or a
// file, or the root falls outside what may be searched. The session's root is always taken.
std::optional<std::string> resolve_root(port::Files& files, const Config& config, const std::string& cwd, const std::string& session_root,
                                        std::string_view requested, std::string& error);

// The commit `root` is checked out at, as "<branch> <short hash>", or the short hash alone when
// detached; empty when the root is not a git work tree or its HEAD cannot be read.
std::string read_head(port::Files& files, const std::string& root);

}  // namespace argus::index

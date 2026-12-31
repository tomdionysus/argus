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
// Thread safety: none; one caller at a time. Waits: the files' reads, and git for at most
// `ignore_deadline` when a path lies below the top of a work tree.

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "argus/index/config.h"
#include "argus/port/files.h"
#include "argus/port/process.h"

namespace argus::index {

inline constexpr std::chrono::milliseconds ignore_deadline{5'000};

// The root `requested` names, absolute and with its links resolved: a name in `config.trees`, or
// a path, absolute or from `cwd`. A path goes to the top of the work tree that holds it; one that
// work tree ignores (git is asked) is in no work tree, and stays the directory it is. Nothing, with the reason in error, when the path is missing or a
// file, or the root falls outside what may be searched. The session's root is always taken.
std::optional<std::string> resolve_root(port::Files& files, port::Process& process, const Config& config, const std::string& cwd,
                                        const std::string& session_root, std::string_view requested, std::string& error);

// The commit `root` is checked out at, as "<branch> <short hash>", or the short hash alone when
// detached; empty when the root is not a git work tree or its HEAD cannot be read.
std::string read_head(port::Files& files, const std::string& root);

}  // namespace argus::index

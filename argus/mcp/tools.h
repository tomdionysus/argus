//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The tools MCP serves, over the same queries as the command line: map, find, show, brief, refs
// and grep. Paths are taken from the session's directory, as the command line takes them from its
// own, or from the top of the root a call names; each call refreshes the index first, so no answer
// comes from a stale one.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "argus/mcp/json.h"
#include "argus/mcp/server.h"
#include "argus/port/files.h"
#include "argus/query/brief.h"
#include "argus/query/find.h"
#include "argus/query/grep.h"
#include "argus/query/map.h"
#include "argus/query/refs.h"
#include "argus/query/show.h"
#include "argus/store/store.h"

namespace argus::mcp {

// What a call answers from: the index of the root holding the session's directory, or of the
// root the call names.
struct Indexed {
  std::string root;
  std::shared_ptr<const store::Snapshot> snapshot;
  std::string stale;    // why the refresh failed, when it did: the answer comes from the index as it stands
  std::string head{};   // what the root is checked out at, for another root's answers
  bool session = true;  // the session's own root
};

// Brings the index up to date with the working tree; nothing, with the reason in error, when there
// is no index to be had.
using Refresh = std::function<std::optional<Indexed>(std::string& error)>;

// The same for the root a call names (a path, or a tree's name), or for the session's when it
// names none; nothing, with the reason in error, when that root may not be searched.
using Open = std::function<std::optional<Indexed>(std::string_view root, std::string& error)>;

// tools/list's array.
Json tool_list();

// An answer's marks for the call log (CallMark bits), the same from MCP and the command line.
unsigned marks_of(const query::MapOutcome& out);
unsigned marks_of(const query::FindOutcome& out);
unsigned marks_of(const query::ShowOutcome& out);
unsigned marks_of(const query::BriefOutcome& out);
unsigned marks_of(const query::RefsOutcome& out);
unsigned marks_of(const query::GrepOutcome& out);

class Tools {
 public:
  Tools(port::Files& files, std::string cwd, Open open) : _files(files), _cwd(std::move(cwd)), _open(std::move(open)) {}

  // Arguments a tool cannot take are refused before the index is touched.
  ToolCall call(const std::string& name, const Json& arguments);

 private:
  port::Files& _files;
  std::string _cwd;
  Open _open;
};

}  // namespace argus::mcp

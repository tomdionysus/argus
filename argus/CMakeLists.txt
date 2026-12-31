#
# Argus - The Code Map
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#


# The library: everything but the composition root. core/ is the domain, text/ the trigram
# index and the regular expressions, port/ the interfaces to the world outside the process,
# system/ their real adapters.
add_library(argus_lib STATIC
  core/answer.cpp
  core/classify.cpp
  core/model.cpp
  core/text.cpp
  index/config.cpp
  index/file_set.cpp
  index/root.cpp
  index/documents.cpp
  index/indexer.cpp
  index/locations.cpp
  lang/c_family.cpp
  lang/outline.cpp
  lang/project.cpp
  lang/parser.cpp
  lang/python.cpp
  lang/rust.cpp
  lang/script.cpp
  lang/shell.cpp
  lang/types.cpp
  lang/walk.cpp
  mcp/json.cpp
  mcp/server.cpp
  mcp/status_line.cpp
  mcp/tools.cpp
  mcp/call_log.cpp
  mcp/usage.cpp
  mcp/upgrade.cpp
  mcp/roots.cpp
  mcp/warmup.cpp
  query/brief.cpp
  query/find.cpp
  query/refs.cpp
  query/resolve.cpp
  query/show.cpp
  query/grep.cpp
  query/map.cpp
  query/status.cpp
  setup/claude.cpp
  store/gc.cpp
  store/probe.cpp
  store/segment.cpp
  store/store.cpp
  text/match.cpp
  text/plan.cpp
  text/probe.cpp
  text/regex.cpp
  text/terms.cpp
  text/trigram.cpp
  system/system_files.cpp
  system/system_process.cpp
  system/system_runtime.cpp
)
target_include_directories(argus_lib PUBLIC ${PROJECT_SOURCE_DIR} ${PROJECT_BINARY_DIR}/generated)
target_link_libraries(argus_lib PUBLIC argus_tree_sitter argus_grammars yaml-cpp::yaml-cpp Threads::Threads PRIVATE argus_warnings)

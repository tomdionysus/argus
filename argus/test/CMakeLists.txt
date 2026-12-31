#
# Argus - The Code Map
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#

# One test binary for the whole tree.
add_executable(argus_tests
  fakes/fake_files.cpp
  brief_test.cpp
  classify_test.cpp
  core_test.cpp
  fake_files_test.cpp
  file_set_test.cpp
  find_test.cpp
  refs_test.cpp
  show_test.cpp
  grep_test.cpp
  indexer_test.cpp
  ioc_check_test.cpp
  json_test.cpp
  mcp_server_test.cpp
  mcp_tools_test.cpp
  lang_test.cpp
  map_test.cpp
  match_test.cpp
  plan_test.cpp
  regex_test.cpp
  root_test.cpp
  roots_test.cpp
  search_property_test.cpp
  segment_test.cpp
  setup_test.cpp
  status_test.cpp
  gc_test.cpp
  store_test.cpp
  call_log_test.cpp
  usage_test.cpp
  upgrade_test.cpp
  warmup_test.cpp
  system_test.cpp
  terms_test.cpp
  documents_test.cpp
  find_words_test.cpp
  project_test.cpp
  trigram_test.cpp
)
target_link_libraries(argus_tests PRIVATE argus_lib argus_warnings GTest::gtest_main)
target_compile_definitions(argus_tests PRIVATE ARGUS_SOURCE_DIR="${PROJECT_SOURCE_DIR}" ARGUS_BINARY="$<TARGET_FILE:argus>")
# The system test runs the built binary.
add_dependencies(argus_tests argus)

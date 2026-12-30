#
# Argus - The Code Map
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#

# libFuzzer targets; they need a clang that ships the libFuzzer runtime (LLVM's clang on Linux).
# Run one as ./fuzz_store -max_total_time=600 corpus/. fuzz_store reads store formats; fuzz_regex
# parses, plans and matches regular expressions; fuzz_outline reads Markdown and CMake outlines;
# fuzz_structure reads every structured language with tree-sitter and the walks; fuzz_json
# parses and writes JSON as MCP carries it.
foreach(target fuzz_store fuzz_regex fuzz_outline fuzz_structure fuzz_json fuzz_project)
  add_executable(${target} ${target}.cpp)
  target_link_options(${target} PRIVATE -fsanitize=fuzzer)
  target_link_libraries(${target} PRIVATE argus_lib argus_warnings)
endforeach()

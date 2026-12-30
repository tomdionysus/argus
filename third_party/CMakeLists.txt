#
# Argus - The Code Map
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#

# tree-sitter and its grammars: their own C, built without Argus's warnings, folded into the
# binary. Nothing of them is installed. See README.md here for the versions.

add_library(argus_tree_sitter STATIC tree-sitter/src/lib.c)
target_include_directories(argus_tree_sitter SYSTEM PUBLIC tree-sitter/include PRIVATE tree-sitter/src)
target_compile_features(argus_tree_sitter PRIVATE c_std_11)
set_target_properties(argus_tree_sitter PROPERTIES C_STANDARD 11 C_EXTENSIONS ON POSITION_INDEPENDENT_CODE ON)
target_compile_options(argus_tree_sitter PRIVATE -w)

set(_grammars
    tree-sitter-c/parser.c
    tree-sitter-cpp/parser.c tree-sitter-cpp/scanner.c
    tree-sitter-javascript/parser.c tree-sitter-javascript/scanner.c
    tree-sitter-typescript/typescript/src/parser.c tree-sitter-typescript/typescript/src/scanner.c
    tree-sitter-typescript/tsx/src/parser.c tree-sitter-typescript/tsx/src/scanner.c
    tree-sitter-rust/parser.c tree-sitter-rust/scanner.c
    tree-sitter-python/parser.c tree-sitter-python/scanner.c
    tree-sitter-bash/parser.c tree-sitter-bash/scanner.c)
add_library(argus_grammars STATIC ${_grammars})
target_link_libraries(argus_grammars PRIVATE argus_tree_sitter)
set_target_properties(argus_grammars PROPERTIES C_STANDARD 11 C_EXTENSIONS ON POSITION_INDEPENDENT_CODE ON)
# The generated tables are large and gain nothing from optimisation beyond -O1; -w because the
# code is not ours to change.
target_compile_options(argus_grammars PRIVATE -w -O1)
# Each grammar includes its own tree_sitter/parser.h by a relative path, from beside its parser.c,
# except the shared TypeScript scanner header in common/, which finds it on its dialect's src.
set_source_files_properties(tree-sitter-typescript/typescript/src/scanner.c PROPERTIES INCLUDE_DIRECTORIES
                            ${CMAKE_CURRENT_SOURCE_DIR}/tree-sitter-typescript/typescript/src)
set_source_files_properties(tree-sitter-typescript/tsx/src/scanner.c PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/tree-sitter-typescript/tsx/src)

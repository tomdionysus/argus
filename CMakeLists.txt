#
# Argus - The Code Map
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#

cmake_minimum_required(VERSION 3.24)

# One number for the repository: the tag, the package and --version.
project(argus VERSION 0.1.12 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Executables at the top of the build tree: ./build/argus, ./build/argus_tests.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(ARGUS_BUILD_TESTING "Build argus_tests (GoogleTest)" OFF)
option(ARGUS_BUILD_FUZZING "Build each fuzz target as its own binary (libFuzzer where the compiler has it)" OFF)
option(ARGUS_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
set(ARGUS_SANITIZE "" CACHE STRING "Build everything with a sanitizer: address (with undefined) or thread")

if(ARGUS_SANITIZE STREQUAL "address")
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
  add_link_options(-fsanitize=address,undefined)
elseif(ARGUS_SANITIZE STREQUAL "thread")
  add_compile_options(-fsanitize=thread)
  add_link_options(-fsanitize=thread)
elseif(NOT ARGUS_SANITIZE STREQUAL "")
  message(FATAL_ERROR "ARGUS_SANITIZE is address, thread or empty, not ${ARGUS_SANITIZE}")
endif()
if(ARGUS_BUILD_FUZZING)
  # Coverage for the fuzzer in everything the targets link, not just in the targets.
  add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

find_package(Threads REQUIRED)
# LLMS.yaml, the project tier (argus/lang/manifest.h).
find_package(yaml-cpp 0.7 CONFIG REQUIRED)
include(GNUInstallDirs)

add_library(argus_warnings INTERFACE)
target_compile_options(argus_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  # The lock annotations are checked, not decorative.
  target_compile_options(argus_warnings INTERFACE -Wthread-safety)
endif()
if(ARGUS_WARNINGS_AS_ERRORS)
  target_compile_options(argus_warnings INTERFACE -Werror)
endif()

configure_file(argus/include/argus/version.h.in ${PROJECT_BINARY_DIR}/generated/argus/version.h @ONLY)

# Binary directories are named apart from the executables, which sit at the top of the tree.
add_subdirectory(third_party)
add_subdirectory(argus lib)
add_subdirectory(tools)

if(ARGUS_BUILD_FUZZING)
  add_subdirectory(argus/fuzz fuzz)
endif()

if(ARGUS_BUILD_TESTING)
  find_package(GTest 1.14 CONFIG REQUIRED)
  add_subdirectory(argus/test test)
endif()

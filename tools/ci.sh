#!/bin/sh
#
# Argus - The Code Map
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#
# One CI step on Debian 13, in GitHub's runner or a local container;
# .github/workflows/ci.yml runs each as its own job.
#
#   tools/ci.sh check      the header block on every source, and clang-format
#   tools/ci.sh release    g++ release build, warnings as errors, and the tests
#   tools/ci.sh clang      the same with clang++ (and -Wthread-safety)
#   tools/ci.sh tidy       clang-tidy's bugprone-use-after-move over every source; any hit fails it
#   tools/ci.sh asan       AddressSanitizer and UndefinedBehaviorSanitizer
#   tools/ci.sh tsan       ThreadSanitizer
#   tools/ci.sh coverage   a coverage build's tests; lcov report build-ci/coverage.info
#
# Builds go under build-ci/ (ARGUS_CI_OUT to move it), with as many jobs as the host has cores
# (ARGUS_CI_JOBS to set them, on a shared machine). Needs g++ cmake ninja-build git
# libyaml-cpp-dev libgtest-dev, and for its step clang, clang-format, clang-tidy or lcov.

set -eu

top=$(cd "$(dirname "$0")/.." && pwd)
out=${ARGUS_CI_OUT:-$top/build-ci}
jobs=${ARGUS_CI_JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)}
step=${1:-}

# Warnings are errors in every build but the sanitizers', where instrumented g++ warns inside
# libstdc++. The release and clang steps hold the warning gate.
configure() {
  dir="$1"
  shift
  cmake -S "$top" -B "$out/$dir" -G Ninja -DARGUS_BUILD_TESTING=ON -DARGUS_WARNINGS_AS_ERRORS=ON "$@"
  cmake --build "$out/$dir" -j "$jobs"
}

# The sources the check reads, by git's list. An empty one is a failure: a check of no files
# would pass.
sources() {
  files=$(git ls-files "$@" ':!:third_party/*') || files=""
  if [ -z "$files" ]; then
    echo "check: git lists no source in $top, so nothing would be checked" >&2
    exit 1
  fi
}

case "$step" in
  check)
    cd "$top"
    missing=0
    # third_party/ is vendored unmodified under its own licences: neither header block nor format.
    sources '*.h' '*.cpp' '*.h.in'
    for f in $files; do
      if ! head -3 "$f" | grep -qx '// Argus - The Code Map'; then
        echo "no header block: $f"
        missing=1
      fi
    done
    [ "$missing" = 0 ]
    echo "check: the header block is on all $(echo "$files" | wc -l) files"
    sources '*.h' '*.cpp'
    echo "$files" | xargs clang-format --dry-run -Werror
    echo "check: $(echo "$files" | wc -l) files are formatted"
    ;;
  release)
    configure release -DCMAKE_BUILD_TYPE=Release
    "$out/release/argus_tests"
    "$out/release/argus" --version
    ;;
  clang)
    CC=clang CXX=clang++ configure clang -DCMAKE_BUILD_TYPE=Release
    "$out/clang/argus_tests"
    ;;
  tidy)
    CC=clang CXX=clang++ cmake -S "$top" -B "$out/tidy" -G Ninja -DCMAKE_BUILD_TYPE=Release -DARGUS_BUILD_TESTING=ON
    cmake --build "$out/tidy" -j "$jobs" --target argus_tree_sitter
    count=$(grep -c '"file":' "$out/tidy/compile_commands.json" || true)
    if [ "$count" -eq 0 ]; then
      echo "tidy: the compile database names no source, so nothing would be checked" >&2
      exit 1
    fi
    if ! run-clang-tidy -p "$out/tidy" -j "$jobs" -quiet -checks='-*,bugprone-use-after-move' -warnings-as-errors='*' \
      -header-filter="$top/(argus|tools)/.*" "$top/(argus|tools)/.*" > "$out/tidy.log" 2>&1; then
      grep -E 'warning:|error:' "$out/tidy.log" | sort -u >&2 || true
      echo "tidy: failed; the last of $out/tidy.log:" >&2
      tail -n 20 "$out/tidy.log" >&2
      exit 1
    fi
    echo "tidy: no value used after it was moved"
    ;;
  asan)
    configure asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DARGUS_WARNINGS_AS_ERRORS=OFF -DARGUS_SANITIZE=address
    ASAN_OPTIONS=detect_stack_use_after_return=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 "$out/asan/argus_tests"
    ;;
  tsan)
    configure tsan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DARGUS_WARNINGS_AS_ERRORS=OFF -DARGUS_SANITIZE=thread
    TSAN_OPTIONS="halt_on_error=1 second_deadlock_stack=1" "$out/tsan/argus_tests"
    ;;
  coverage)
    configure coverage -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS=--coverage -DCMAKE_EXE_LINKER_FLAGS=--coverage
    find "$out/coverage" -name '*.gcda' -delete
    (cd "$out/coverage" && ./argus_tests)
    ignore=inconsistent,inconsistent,mismatch,negative,unused
    lcov --quiet --capture --directory "$out/coverage" --ignore-errors "$ignore" --output-file "$out/all.info"
    lcov --quiet --extract "$out/all.info" "$top/argus/*" --ignore-errors "$ignore" --output-file "$out/library.info"
    lcov --quiet --remove "$out/library.info" "$top/argus/test/*" "$top/argus/fuzz/*" --ignore-errors "$ignore" --output-file "$out/coverage.info"
    rm "$out/all.info" "$out/library.info"
    lcov --summary "$out/coverage.info" --ignore-errors "$ignore"
    ;;
  *)
    echo "usage: tools/ci.sh check|release|clang|tidy|asan|tsan|coverage" >&2
    exit 2
    ;;
esac

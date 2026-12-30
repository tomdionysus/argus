# Contributing to Argus

The working rules are in `CLAUDE.md`; this is the short form for a person.

- Branch from `develop` as `feature/<short-name>`; merge back into `develop`.
  `main` is the last release.
- Build with `-DARGUS_BUILD_TESTING=ON -DARGUS_WARNINGS_AS_ERRORS=ON` and run
  `./build/release/argus_tests` before asking for a merge. All tests pass, the
  count does not drop.
- Format the files you changed with `clang-format -i`.
- New behaviour comes with the test that the design asks for, written first.
- Code outside `tools/argus.cpp` and `argus/system/` does not name the
  world outside the process; it takes a port. The `IocCheck` test says where.
- No new dependency without agreement. No emoji. British spelling.
- Every source file starts with the GPLv3 header block in `CLAUDE.md`.

# Argus: completed

Items move here from `ACTIVE.md` as they land, newest first, with their test
counts.

## 0.1.12: a root its work tree ignores (2026-12-31)

472 of 472. A wrong answer in 0.1.11, reported by Macha within the hour:
`find name=LiveChannelsApi root=<macha>/build/scratch/ch-tree`, a `git
archive` extract with no `.git` in an ignored directory of the session's
tree, was answered from the session's own checkout, with no line naming a
root. `index::resolve_root` sent every path to the nearest `.git` above
it. It now asks git (`check-ignore -q`, five seconds at most, through
`port::Process`) whether the work tree ignores the path: if so the
directory is its own root, walked as a plain directory, and the answer's
first line names it; a directory the tree holds, or one git cannot speak
of, goes to the top as before. Checked on Macha's tree by hand: the
extract's constructor (`const TimeSource& time`), not the checkout's.
`ResolveRoot.ADirectoryItsWorkTreeIgnoresIsItsOwnRoot`,
`ADirectoryItsWorkTreeHoldsGoesToTheTop`, `ATopIsTakenWithoutAskingGit`.

## 0.1.11: roots, (b), small items, bounded upgrade checks, Tenkai's Scene (2026-12-31)

469 of 469. Released from the old line on Tom's word ("Yes, release as
0.1.11", ruling 14): the sessions' main gap was answering only from the
main checkout, and the root argument was already built. 0.2.0 stays the
first release of the plugin harness (`2026-12-31-plugin-harness.md`).

- Tenkai's wrong answer (469; structure version 7). `brief Scene --path
  lib/Scene.ts` said "2 references; 125 references to other `Scene`s left
  out" and "tests: none". The class is declared `class Scene extends
  Container` and exported later by `export default Scene`;
  `Resolver::module_own` took a declaration without `export` in a module
  as the file's own, so every importer's use was another's. The script
  walk now records each local name an export statement names
  (`RelationKind::exports`; a re-export `from` another module names
  nothing), and `module_own` reads them. A path given to brief leads the
  head with the definition under it, and the head's kind is that
  definition's. On Tenkai's tree: 69 references outside the tests, 8 by
  name only, 50 in the tests. `Lang.ANameExportedByItsOwnStatementIsRecorded`,
  `Refs.AClassExportedByALaterStatementIsItsImporters`,
  `Refs.WhatAModuleExportsByStatementLeavesTheRestItsOwn`,
  `Brief.AClassExportedByALaterStatementIsCreditedItsImportersUses`,
  `Brief.ThePathGivenLeadsTheHead`. Known limit, for the `script` plugin:
  two modules' exported declarations of one name are one candidate, so a
  path leads the head but does not divide their uses.
- The root argument on every tool and verb, `allow:` and `trees:` in the
  config (447 tests; Config 2, ResolveRoot 9, ReadHead 5, Roots 5,
  McpTools 4). `index::resolve_root`, `read_head`, `mcp::Roots` (four
  other roots open, least recently used out), `mcp::Open`, `--root`.
- (b), each checked on the reporter's tree with the built binary (451):
  - constructor calls from member and base initialisers (Macha
    service.cpp:60, test_support.hpp:488);
  - `make_unique`, `make_shared` and kin type a local as the smart pointer
    (tomcully.com redis_store_test.cpp:115);
  - a conditional's arms type a local when both agree (Dannan
    net_client_test.cpp:426, :427);
  - a test macro with a string, `MACHA_FAST_TEST("suite", name) { }`, is
    one definition, so its locals are tracked (Macha `off.handle`, :491).
- Small items:
  - grep and refs that find nothing name the paths that match no file
    (Ilmarinen; 452);
  - grep `-A` and `-B` are one-sided (Dagda; 453);
  - a refs line holding more than one use says `(2 calls)` (tomcully.com;
    454);
  - merged overloads are named once each, a definition ahead of its
    declaration (Tir ML; 455);
  - brief's head reads `callers outside the tests:` when the tests have
    calls (Forest Quest, Macha; 456).
- The upgrade checks are bounded (the LDC; 459). Each server's check runs
  its children under `upgrade.lock` (flock) in the cache directory. The
  first server to ask the new binary its version keeps the answer in
  `upgrade-version`, by the binary's identity, for the rest. A check that
  misses the lock in two seconds is tried again after the next answer.
  `Upgrade.ServersCheckOneAtATime`, `TheVersionIsAskedOnceForAllServers`,
  `AHolderThatDiesHoldsNothing`.
- (c), the name-only rules built before the freeze:
  - a name matches definitions in its own language family only (460;
    `Refs.MatchesComeFromTheSameLanguageOnly`; Forest Quest 59 checked by
    hand);
  - production code is never matched to a definition only the tests hold
    (461; `Refs.ProductionCodeNeverReachesIntoTheTests`; case 49's fixture
    moved from test/ to net/);
  - a call by name only matches what may be called (462;
    `Refs.ACallByNameMatchesOnlyWhatCanBeCalled`);
  - two or more callees not defined in the index fold to one closing line
    in refs and brief (464; `CalleesNotInTheIndexAreFoldedToOneLine`).

The root design as approved and built:

- `root` (a path) on map, find, show, brief, refs and grep; `--root <path>`
  on each CLI verb. Absolute, or relative to the server's directory; it
  goes to the top of its git work tree (a worktree's own `.git` file
  counts), or stays the directory when there is none, as the session's
  root does now. A missing path, or a file, is an error that says so.
- Every root, by path or by name, must fall inside a prefix of `allow:`
  in config.yaml, symlinks resolved first; one outside is refused with an
  error naming the list (the LDC's condition: the sessions' filesystem
  boundary, on this Mac /Users/tom/devroot and /Users/tom/.claude). With
  no `allow:`, only roots inside the session's own root (its worktrees)
  are taken. The config file is Tom's to write.
- The answer's paths are relative to that root. Its first line names the
  root and HEAD only when they differ from the session's (Decisions).
- The session's root keeps its warmup. Another root is refreshed on its
  call, as the CLI does: a cold index is 0.3 to 2 s on the benchmark's
  trees. The same store, under its own hash, with the same writer lock,
  so two sessions never build one root twice. The server keeps at most
  four other roots' snapshots open, the least recently used folded
  first. No new process and no daemon.
- The call log and the session log record each call's root.
- Then the configured trees: `trees:` in config.yaml, names to paths
  (on a build machine's own config, `dannan-include:
  /usr/include/dannan`; on this Mac a tree under devroot), so `root` may be a name. A
  tree that is not a git work tree is indexed as a directory (every file
  under it, less the exclusions). A tree is searched only when asked
  for: one root per answer.
- One release, 0.2.0. Closes theme (e) in
  part, 53, the worktree half of 54, and Macha's gap report.

## 0.1.10: a field's type from its own file's type (2026-12-31)

Released at once for a wrong answer (Tom, Decisions). 422 of 422.

- A field's or member's type is read from the type of the name defined in
  the use's own file; where that file has none, the other definitions must
  agree, else the use stays by name. Before, the first type of the name in
  any file was taken, so each test's anonymous-namespace `struct Rig { X
  api; }` took one file's X (Macha). `Refs.AFieldIsReadFromItsOwnFilesType`.

## 0.1.9: receiver chains, the stale mark, grep's options, the store by release, the benchmark (2026-12-31)

Batched (Tom: no release for a small group). 421 of 421.

- (b), receiver chains: in C and C++ a receiver is recorded as its chain and
  followed through fields' declared types, methods' and functions' return
  types, a container's element, smart pointers, `auto` locals, `[x = e]`
  captures and range-for elements; a chain not followed falls back to its
  last step's old rule. `T x(a, b)` in a body with bare names is a local.
  Structure version 6. `Refs.ResolvesThroughAReceiverChain`,
  `Lang.TheTypeOfAnElement`, `Lang.AVariableBuiltFromNamesIsALocal`.
- brief gives merged overloads' calls each their own section, and a call of
  the merged name says "one of N overloads", the use's file first (Tir ML,
  split_words).
- An answer from a binary about to be replaced starts "argus X answered;
  argus Y is installed and takes over shortly"; no other answer carries a
  version (Dannan; Tom's "Only when it differs").
- grep takes `--literal`, `--context`, `-A` and `-B` (Ilmarinen, Dagda,
  Forest Quest).
- The C++ casts and `typeid` are operators, not calls (Nightcap 66).
- The store is `f1.1.6-<release>/` (structure 6); gc removes an older
  format's directory once it is empty.
- The benchmark (I1): `bench/` holds 22 pinned lookups from ten projects,
  their true answers checked by grep, and `bench/run.py`, which indexes
  each tree cold and measures every lookup against its grep-and-Read route,
  with a process watch. Develop baseline before (b): 8 right, 8 partial, 6
  missed, 0 wrong. On 0.1.9: see `bench/results/0.1.9.md`.

## 0.1.8: merged overloads said, module-local declarations, CMake uses, the quiet-moment move (2026-12-30)

Under the iteration cycle. 411 of 411.

- Stores built before a walk changed are parsed again: the walks' output is
  pinned on every field they write, and `core::structure_version` is 5
  (Tenkai's 68 retest, red on 0.1.7 from 0.1.6's stored parses).
  `Lang.TheStructureVersionPinsTheWalks`.
- A resolved answer on a name whose callables have more than one parameter
  list says "(N overloads, not told apart)", in refs and brief (Tir ML 2).
  `Refs.MergedOverloadsAreSaid`, `Brief.MergedOverloadsAreSaid`.
- A top-level JS or TS declaration a module does not export is its file's
  alone, and a file declaring the name for itself means its own (Nightcap
  63). `Brief.AModulesOwnDeclarationIsItsFilesAlone`.
- A CMake target is used where `target_*`, `add_dependencies` and
  `set_target_properties` name it; one target of the name resolves them
  (Nightcap 64: "8 references to nightcap_warnings").
  `Refs.ACMakeTargetIsUsedWhereTargetCommandsNameIt`.
- A server notices an install between requests and moves at the next quiet
  moment, with or without a call; the guards stay (buffer empty, answers
  written, first refresh done). The stream waits with `select`: macOS's
  poll never reports the end of a named pipe. `McpServer.RunsIdleWhileNoInputComes`,
  `SystemRuntime.TheStdioStreamWaitsForInputUntilADeadline`,
  `SystemFilesTest.TheStdioStreamSeesTheEndOfANamedPipe`,
  `SystemFilesTest.ARunningServerUpgradesInPlace` (moves with no call).
- `argus refs --kind <kind>` as the MCP tool names it, `uses` included
  (Tenkai). `SystemFilesTest.RefsTakesKindAsTheToolNamesIt`.

## 0.1.7: wrong answers from the 0.1.6 retests, one parse per root (2026-12-30)

Under the iteration cycle. 403 of 403.

- A callee bound by a parameter or local in scope reads "local", never
  another file's definition; JS and TS declare their parameters and locals
  (Tenkai 68, 13). `Refs.ACallOfAParameterOrALocalIsLocal`.
- A doc comment's grep hit is labelled with the member it documents
  (Tenkai 69). `Grep.LabelsADocCommentWithWhatItDocuments`.
- `refs includes` of a path the index does not hold lists only includes
  written as exactly it, "as written; it is not in the index"; a basename is
  never "resolved by path" (Dannan 71).
  `Refs.NothingResolvesToAPathNotInTheIndex`.
- grep takes `--path` and `-n` (a no-op); refs given a second word says to
  narrow with `--path`; the usage puts `status` beside `index` (Dannan,
  Forest Quest, Ilmarinen, Dagda, AthenaSIP).
  `SystemFilesTest.GrepTakesPathAndN`.
- A refresh with more than 64 files to read holds the store's `build` lock
  for its parse and stats again under it, so ten servers starting on one
  root parse it once; it says "0 indexed (n by another process
  meanwhile)". The upgrade's warm-up runs `index --background` at a lower
  priority (the LDC, accepted). Dannan cold: one 1.98 s, ten together 2.2 s
  (24.1 s before). `Indexer.ABuildThatWaitedForAnotherParsesNothingAgain`,
  `Indexer.ASmallChangeTakesNoBuildLock`, the status and upgrade tests.
- A function in an anonymous namespace is its own file's (Tir ML).
  `Refs.AnAnonymousNamespaceFunctionIsItsOwnFiles`.
- brief's overrides keep to the method's language family (Forest Quest).
  `Brief.AnOverrideIsInTheMethodsOwnLanguage`.

## 0.1.6: servers upgrade themselves, the call log, a status line deadline (2026-12-30)

Under the iteration cycle; the upgrade accepted by the LDC as a patch.
395 of 395.

- Every call, MCP and CLI, appends a line to `calls/<date>.tsv` with its
  marks (`empty`, `fallback`, `name-only`, `stale`); 8 MiB a day, 7 days
  kept. `Files::append`, `mcp/call_log`.
- The status line is `mcp::run_status_line`, under a lock per session,
  and ends within 1 s whatever the store does
  (`SystemFilesTest.TheStatusLineEndsAtItsDeadline`).
- grep reads `\|` as alternation when the literal bar finds nothing, and
  says so (Tom: "Fallback on empty").
  `Grep.ReadsABasicAlternationWhenTheLiteralFindsNothing`.
- A running `argus mcp` moves to a new binary installed over its own: it
  checks the binary with `--version` (2 s, killed and reaped past it) and
  lets it index (60 s, best-effort) on a thread of its own, then execs
  `argus mcp --resume <state>` on the same pid and stdio once the answer
  is written, no input waits and the startup refresh is done. It does not
  retry a refused identity and never runs the same version again.
  `initialize` declares `tools.listChanged`, and a resumed server whose
  tools differ sends `notifications/tools/list_changed`. Every pipe end is
  close-on-exec. The LDC's six conditions each have a red: upgrade_test
  (10), mcp_server_test (4), Usage.AResumedLogKeepsItsRecord,
  Warmup.SaysWhileTheStartupRefreshRuns,
  SystemFilesTest.ARunningServerUpgradesInPlace (same pid, no new fds),
  AChildPastItsDeadlineLeavesNothing,
  SystemRuntime.TheStdioStreamSaysWhenInputWaits.

## 0.1.5: no answer wrong without a mark (2026-12-30)

The LDC's group (ii), under the iteration cycle. 358 of 358.

- A lambda annotated before its trailing return (`[&](..) REQUIRES(m) ->
  T {`) no longer breaks the parse of the function around it: Dagda's
  run_write ended 48 lines early, and every call after the lambda had no
  caller (note_owed). Not a 0.1.4 regression. `]` is a declarator end, `->`
  a continuation, `mutable` a qualifier.
  `Lang.AnAnnotatedLambdaKeepsItsFunctionWhole`; structure version 3,
  stores under `f1.1.3/`.
- 43: a receiver takes its type only from definitions in its own language
  family; Ilmarinen's TS `api` had taken a C++ test field's type and its
  call was "another `whoami`'s". The same fault hid 37 (ForestGame.ts:201
  `k.tend` was in neither caller list). `Refs.AReceiverTakesNoTypeFromAnotherLanguage`,
  `ABareReceiverIsNoUnrelatedTypesField` (a guard, green at once),
  `ACallbackParameterCallIsListed`.
- 43, 50: with one definition of a name, uses ruled out are "something
  else named `x`", not another definition's.
  `Refs.AUseRuledOutWithOneDefinitionIsNotAnothers`; LeavesOutALibraryType
  and AGlobalNameIsNoMember take the new wording.
- 49: a callee through a base the index does not define is `through a
  base:` and its overrides, never one override (Dagda's
  CheckedContext::readiness). `Refs.ACalleeThroughAnUnindexedBaseIsMarked`.
- 55 (Dannan): a name with several definitions has its resolved uses
  grouped under the definition each resolves to, and is judged against up
  to 128 definitions (was 32; `refs callers stop` over Dannan 0.39 s, the
  commonest names under 0.2 s). `Refs.GroupsResolvedCallsByTheirDefinition`;
  SaysWhenTheNameIsShared takes the title.
- 40 (AthenaSIP): a shell function's scope is its file; a call is to its
  own file's function or a sourced file's. `Refs.AShellCallIsItsOwnFilesOrASourcedFiles`.
- 33: a scoped name whose scope is an indexed type without that member is a
  miss naming the type's members, in refs, callees and brief, not the bare
  name's uses. `Refs.AScopedMissNamesTheScopesMembers`, brief's
  SaysWhenNothingIsNamed.
- 56 (Dagda, a header declaration and its body as two definitions) was the
  span fault; closed with it.

## 0.1.4: annotation macros, every piece counts (2026-12-30)

The first group of the iteration cycle (Tom, 2026-12-30). 349 of 349.

- C and C++ are read through their macros: an export macro between
  `class`, `struct` or `union` and the name (`class DAGDA_EXPORT Node`), and
  a call-shaped macro after a declarator (`_m DANNAN_GUARDED_BY(x)`,
  `void f() REQUIRES(m)`), are blanked byte for byte in the text the parser
  reads. Types keep their names, bases and members; the macro is neither
  a definition nor a call (Dannan, Dagda, Lugh: theme (a); Dagda 50, a bare
  call inside Node::open, now resolves). `Lang.AnExportMacroIsNotTheTypesName`,
  `Lang.AnAnnotationMacroIsNotADefinitionOrACall`. `core::structure_version`
  is 2 and the pinned sample holds a macro case, so every store (now under
  `f1.1.2/`) is built again on first use.
- find's word fallback counts every piece of the name: one the index never
  keeps (a stop word, too short or too long) means no fallback (Forest
  Quest's `NoSuchThingAnywhere`). `FindWords.AFallbackCountsThePiecesTheIndexDrops`.

## 0.1.3: removed files leave the cache, a stricter miss (2026-12-30)

From the sessions' first usefulness reports. 346 of 346.

- A store whose older segments still hold a file a newer one removed is
  folded at the next fold whatever its count, so excluded or deleted text
  leaves the cache (tomcully.com's CV/, fault 11).
  `Indexer.ARemovedFileLeavesTheCacheAtTheNextFold`.
- find: a bare name that finds nothing falls back to words only among
  definitions in code holding every word, and says it is "the nearest by
  words, not by the name" (faults 7 and Macha's 1, Tom's choice "Keep
  fallback, stricter"). `FindWords.AFallbackNeedsEveryWordOfTheName`,
  `AFallbackTakesNoHeading`.
- The command line: a word that is not a command says so; one with a space
  says it came as one word (fault 1, zsh's unsplit `$c`). Exits were
  already 2 for every refusal (faults 6, 20 read a pipe's status).
- The status line follows `workspace.project_dir`, not a `cd` (Dagda).

## 0.1.2: the status line, `/argus` and indexing at start (2026-12-30)

Tom found no status line shown after the install, then "no index yet" on
it. Neither was a fault of the status line: nothing turned it on, and no
call had yet built the project's index. On `develop`, not cut.

- `argus setup claude` sets `statusLine` in the user settings to this
  binary's absolute path and `statusline`, refreshing every 10 s (the path
  is absolute because `~/.local/bin` is on the PATH only in an interactive
  zsh here). A status line that runs `argus statusline` from any path is
  Argus's and is replaced in place; any other is left, and the report says
  what to set by hand. `--remove` takes out only Argus's.
- It writes the user skill `skills/argus/SKILL.md` beside the settings:
  `/argus <verb> [arguments]` has Claude run this binary with them, `index`
  with none, and show the output as printed; `disable-model-invocation`,
  only that command in `allowed-tools`. A `SKILL.md` without Argus's
  marker line is left; `--remove` deletes only Argus's. Whether
  `$ARGUMENTS` is substituted inside a `!` pre-run block is undocumented,
  so the skill does not rely on it; it costs a model turn.
- `argus mcp` refreshes its project's index on a thread of its own as it
  starts (`mcp::Warmup`), as the design's process model already said: the
  handshake is answered at once (9 ms, as before), a call that arrives
  meanwhile waits and then catches up, a failure at start is logged and
  met again by the first call. Checked end to end on a scratch project:
  indexed with no call made.
- Installed to `~/.local/bin/argus` and set up on this Mac. 343 of 343 on
  macOS (17 new: `StatusLineSetting.*`, `SlashCommand.*`, `Warmup.*` and
  four `SetupClaude.*`), IoC check green.

## 0.1.1: upgrades while sessions run, and `argus setup claude` (2026-12-30)

- U1: stores live at `~/.cache/argus/f<manifest>.<segment>.<structure>/
  <16-hex root hash>` (today `f1.1.1`), so an old and a new server on one
  project each keep their own index instead of rebuilding each other's.
  `gc` sweeps every format directory and the flat 0.1.0 layout by the same
  rules, and forgets a named root in all of them; it never removes the
  format directories themselves. README "Upgrading". 309 of 309.
- `argus setup claude [--remove]`: `claude mcp remove`, then `claude mcp
  add-json --scope user` with this binary's resolved path and
  `alwaysLoad`; then `mcp__argus__*` into `permissions.allow` of
  `$CLAUDE_CONFIG_DIR/settings.json` or `~/.claude/settings.json`, member
  order kept, written as Claude Code writes it (`write_json_indented`),
  the old file kept as `settings.json.argus.bak`; settings it cannot
  parse are left alone. `Environment::executable()` on the port (macOS
  `_NSGetExecutablePath`, Linux `/proc/self/exe`, both resolved). README
  steps 3 and 4.
- A smoke run against a scratch `CLAUDE_CONFIG_DIR` found that a second
  `--remove` failed: the process port sent a child's stderr to /dev/null,
  and claude says 'No MCP server named "argus" in user scope' there. The
  port now keeps the first 4 KiB of stderr apart in `ProcessResult::err`
  (both pipes drained together); setup matches that message and quotes
  stderr when claude fails. Rerun: add, add again, remove, remove again
  all right, the real `~/.claude.json` untouched. 326 of 326 on macOS, IoC
  check green.

## `brief`, the seventh tool (2026-12-30)

269 tests on macOS (AppleClang 17, Release, warnings as errors) and 269 of
269 on Linux (corvus-mars, g++ 14.2.0 Debian, Release, warnings as errors,
no warning), up from 260. No store format changed. Installed to
`~/.claude/bin` at this state. Tom's order of 2026-12-30: a new tool, not
an argument of `show`. In the same Linux run `fuzz_json` ran 2,624,194
inputs in 601 s without a crash.

For a definition, in one answer: where it is, its signature and comment,
who calls it, what it calls, what it overrides and what overrides it, its
implementations, and the tests that use it. The design's "brief" section
is the description; the README has the command.

- Nine `Brief.*` tests (`argus/test/brief_test.cpp`), eight watched
  failing against a stub and one (`SaysWhenASectionShowsNothing`) against
  the first code; the MCP tool's in `McpTools.*`
  (`ListsFiveToolsInLittleSpace` is now `ListsItsToolsInLittleSpace`, with
  six names under the same 6,000 bytes).
- The query is `argus/query/brief.cpp`; the verb `argus brief
  [--path] [--budget] <name>`; the MCP tool `brief` {name, path}.
- `refs` shares its judging with it and its 23 tests guard the shared
  forms: `judged_uses`, `clean`, `Resolver::derives` and `is_type` in
  `resolve.h`; `callee_rows`, `implementations_of`, `lines_at` in
  `refs.h`; `enclosing_label`'s `own_line` flag in `grep.h`.
- The budget is shared by need: the shortest section first, each taking
  the lesser of its need and an equal part of what is left. A section cut
  short keeps room for its closing line; one that shows nothing says
  "not shown" without counting again; one whose rows take no more room
  than that line is given whole.
- On this tree: `brief Resolver::judge` gives its two callers and nine
  callees in 14 lines; `brief Snapshot` its 79 uses by file and
  definition; `brief Files::map` its five callers and two overrides.
- Seen and not mended: an alias of a type in another scope (`using Files
  = port::Files`) is a second definition of the name, so `brief Files`
  lists two and `brief port::Files` is needed. A field declared with a
  trailing macro is still taken for a method named for the macro (an
  earlier finding).
- `build/scratch/brief-world` (its own git root) holds the tests' world
  as real files.

## Ranking before the cut (2026-12-30)

260 tests on macOS (AppleClang 17, Release, warnings as errors) and 260 of
260 on Linux (corvus-mars, g++ 14.2.0 Debian, Release, warnings as errors,
no warning), up from 248. No store format changed. Installed to
`~/.claude/bin` at this state.

Findings 3 and 4 of the evaluation: code that is not a test
first, vendored code last, and the last line says what was dropped by
group ("27 in tests not shown"). A vendored tree is one line in `map`.
Twelve new tests
(`Origin.*` three, `Answer.SaysWhereWhatItLeftOutStands`,
`Refs.ListsOwnCodeBeforeTestsAndVendoredCode`,
`Refs.SaysWhereTheHitsItCutStand`, the same two for `Grep`,
`Find.ListsOwnCodeBeforeTestsAndVendoredCode`, `Map.AVendoredTree*`
three), ten watched failing first; `Refs.CutsAtTheBudget` now expects
the new note. As built:
- `core::origin(path)` (`core/classify.h`): own, test or vendored, by
  the path alone, case ignored; the names are in the README and the
  header. Vendored wins.
- `refs` (all four kinds that list files), `grep` and `find` list own
  code, then tests, then vendored code, each in path order; in `refs`
  inside each group; in `find` after closeness for close matches.
- `core::Answer` counts what it left out by origin: "... 22 more not
  shown, all in tests; ...", "... 193 more not shown (1 in tests); ...",
  and as before when all of it is own code.
- `map` of a directory gives a vendored tree one line ("vendored, 134
  files: a/, b/, ..., and 2 more", six named) unless the path asked for
  is the tree or inside it; its names do not stand for its parents.
- On this tree: the root `map` fits 500 tokens with every directory of
  ours; `refs callers refresh` shows the nine in `tools/` first and
  ends "22 more not shown, all in tests".
- No store format changed: nothing is rebuilt.

## Step 5 (MCP), the status line, and `refs` that can be trusted (2026-12-30)

248 tests on macOS (AppleClang 17, Release, warnings as errors) and 248 of
248 on Linux (corvus-saturn, g++ 14.2.0 Debian, Release, warnings as
errors, no warning), up from 199. Structure version 3, segment version 7.
The text below is the working record as it stood in `ACTIVE.md`: the
design of `refs`' judging as worked out, its three increments, then MCP and
the status line as built.

State: increment 1 is done and green: 232 of 232 tests on macOS (three new:
`Lang.AUseSaysHowItWasWritten`, `Lang.TheTypeAnAccessReaches`,
`Lang.AUseSaysHowItWasWrittenInEveryLanguage`; they failed to compile
before the code, and pass with it). `core::structure_version` is 2 and the
pinned hash is 4150547889394114813, now over the written lines too. Nothing
downstream reads `form` or `via` yet: the store drops them (increment 2,
next), so `refs` answers as before. On `tools/argus.cpp` the walk gives
`count 582 typed mcp::SessionLog` and `refresh 103 typed index::Indexer`,
the other `refresh` calls bare; of 1734 uses, 768 local, 363 bare, 232
typed, 227 qualified, 78 on a named receiver, 66 unknown (most on `auto`
locals). `build/scratch/forms <file> [name|form]` prints them.

Increment 2 is done and green: 235 of 235 on macOS (three new:
`Segment.ReferencesKeepHowTheyWereWritten`, `Segment.RefusesForgedVias`,
`Store.CompactionKeepsHowAReferenceWasWritten`; they did not compile before
the code). Segment version 7: section 10 holds each distinct via once, in
byte order (8-byte entries, checked at parse); a use in a run is the file
delta, then `(line delta << 4) | (form << 1) | call`, then a via index for
the forms that are reached through something. A form of that kind with no
via is stored as unknown; a via index or form that is not one ends the
run's list, not the parse. `Reference` has `form` and `via`; compaction and
the fuzz probe carry them. Measured on Boost's headers (7.6 million uses:
5.24 million bare, 1.30 local, 0.89 qualified, 0.08 typed, 0.05 member,
0.03 pointed, 0.03 unknown): the segment went from 166 MB to 170.8 MB
(2.9%), the runs from 15.3 MB to 19.5 MB (2.6 bytes a use), the via table
0.2 MB; the serial parse was 59 s (74 s to 80 s when last measured, on a
busier machine), so the walk's new work does not show. The files changed
in both increments are formatted. A test defect found on the way and
mended: `Segment.RefusesForgedReferences` read a reader whose bytes were a
dead temporary. Next: increment 3, the query.

As built, where it differs from the notes below: `Grammar` has `accesses`,
`self` (the node type of `this` or `self`; Python's `self` is a plain
name), `variable` (the node type of a name that can be a local),
`declared` and `reach`. Locals are kept only inside a function or method
symbol, at most 1024 for one; a via is at most 128 bytes, else the use is
unknown. A local's type is the declaration's type node as written, plus
`*` where its declarator points. `template_type` is a wrap too. Rust has
`scoped_type_identifier` as a scope. The parse time has not been measured
again until increment 2 (above).

Increment 1, the model and the walks:
- `core::OccurrenceForm` (bare, local, qualified, member, pointed, typed,
  unknown) and `Occurrence::form`, `Occurrence::via`:
  - bare: `name`. local: `name`, a local or parameter of the enclosing
    definition (never a use of an indexed definition).
  - qualified: `via::name`, via the qualifier as written, template
    arguments dropped (`a::b`); a global `::name` is qualified via `::`
    (structure version 3; it was bare).
  - member (`x.name`) and pointed (`x->name`): via is `x` (`this`, `self`
    included), or `.x` when x is itself a member (`a.x.name`).
  - typed: the receiver is a local or parameter with a declared type; via
    is the type the access reaches (`reached_type`). A local whose type
    does not say (`auto`) gives unknown.
  - unknown: on an expression (`make().open()`), a designated initialiser
    (`.x = 1`): nothing to resolve by.
- `lang/types.h` (new, pure text, no tree-sitter; the query uses it too):
  `reached_type(language, declared, arrow)`: through `.` the outermost type
  less arguments; through `->` what a `*` points to, else the first template
  argument (smart pointer, optional), else nothing; nothing for `auto`,
  `decltype`, a nested name after arguments. `declared_type(language,
  signature, name)`: a field's or variable's type from its signature.
- `Grammar` gains, with defaults so the five initialisers still compile:
  a table of accesses (`{parent type, name field, holder field, kind}`:
  member, scope, wrap such as `template_function`, loose such as
  `field_designator`), the `self` word, a `declared` hook (a node to the
  locals it declares with their types as written: C family `declaration`,
  `parameter_declaration`, `optional_parameter_declaration`,
  `for_range_loop`, only inside a function or method symbol) and `reach`.
  `Walk::occurrences` keeps the locals of the innermost enclosing symbol,
  cleared when it changes. C family: `field_expression` (argument, field;
  `->` read from the text between), `qualified_identifier` (scope, name,
  nested ones joined outermost first), `template_function` and
  `template_method` as wraps. Script: `member_expression` (object,
  property). Python: `attribute` (object, attribute). Rust:
  `field_expression` (value, field), `scoped_identifier` (path, name).
  Shell: all bare. The other languages' locals come later (without them a
  local is bare, which is only less precise).
- `Lang.TheStructureVersionPinsTheWalks` adds the written lines to its
  hash; `core::structure_version` goes to 2.

Increment 2, the store (segment version 7): a use is varint file delta,
then varint `(line delta << 4) | (form << 1) | call`, then for a form with
a via a varint index into a new section of via strings (offset and length
entries into the strings, checked at parse; the index checked as read, a
bad one ends the run). `store::Reference` gains form and via; compaction
(`merge` in `store.cpp`), the probe and `check_references` carry them. The
cost on Boost measured against today's two bytes a use.

Increment 3, the query (`query/refs.cpp`): `classify(use, definitions)`
gives resolved, by name, or ruled out, for the target's definitions (those
sharing its qualified name) with scope S; "member" means the parent symbol
is a class, struct, union, interface, trait or impl (an unscoped enum's
values count as namespace-level):
- local: ruled out.
- qualified via V: resolved when S ends with V at a separator (`Self` is
  the enclosing type); ruled out when V names another definition's scope, a
  known namespace or type, or begins `std`; else by name.
- typed via T: ruled out when the target is not a member; resolved when S
  ends with T, or T is a base of S or derives from it (the base and
  implements relations, transitively); ruled out when T is known (begins
  `std`, a builtin, a type in the index; an alias is followed once through
  its signature); else by name.
- member and pointed via x: `this` or `self` is the enclosing symbol's
  type; else x is a field of the enclosing type or its bases, then a
  variable or constant by that name, then (script languages) a type or
  module of that name, then, as for `.x`, every field named x in the index
  when they agree on a type; the type goes through `declared_type` and
  `reached_type` and is then judged as typed. Unresolved: by name.
- unknown: by name for a member, ruled out otherwise.
- bare: for a member, resolved when the enclosing symbol is in S or a type
  derived from it, else ruled out. Otherwise ruled out when the enclosing
  type has its own member of that name; resolved when the file reaches the
  definition's files through its includes or imports and no other
  namespace-level definition of the name; by name when it reaches several
  or none (includes resolve by path alone, so "none" proves nothing).
- Reachability: transitive, over the include and import relations, the
  edges keyed by the target's last path component so a round does not test
  every edge against every file.
- An unscoped target takes the best class over every definition of the
  name; a name with no definition is all by name, as now.
- The answer: "N calls to X (places); M more matched by name only; K uses
  of other `name`s left out", the resolved hits, then "matched by name
  only:" and those. `callees` runs the same classification per call:
  resolved names the definition; else "by name:" with the candidates; else
  "not defined in the index".
- Expected on the trial: `SessionLog::count callers` 5 resolved, 2 by name
  (`(deadline - elapsed).count()`, `duration_cast<...>(...).count()`), 15
  left out; `Indexer::refresh callers` under `tools/` 1 resolved.
- Then the tool descriptions (`mcp/tools.cpp`), README, and the Linux run.

Increment 3, state (2026-12-30): written, and 248 of 248 tests pass on
macOS. `query/resolve.{h,cpp}` (new: `Resolver`, `Candidates`, `Use`,
`Sure` with ruled out, by name, related, resolved; `definitions_of` and
`ends_scoped` moved there), `query/refs.cpp` (`refs` and `callees` use it;
`whose` names a call's definition), `argus/CMakeLists.txt`. The old
tests' expectations follow the new answer. The design's tests, all in
`refs_test.cpp` unless said: `ResolvesACallByItsReceiver`,
`ResolvesAFreeFunctionByItsQualifier`, `MarksACallThroughABase`,
`ResolvesAnInheritedMember`, `ResolvesThroughThisAndAField`,
`LeavesOutALibraryType`, `FollowsAnAlias`,
`DecidesBetweenRivalsByWhatTheFileIncludes`,
`ResolvesABareCallByScopeAndIncludes`,
`NamesTheCandidatesOfACallMatchedByName`, `CutsTheHitsMatchedByNameFirst`,
`AGlobalNameIsNoMember`, and `Lang.AGlobalNameIsWrittenThroughTheGlobalScope`.
The tool description (`mcp/tools.cpp`) and the README say what `refs` does.

Structure version 3 (was 2): a global `::name` is written as qualified
through `::`, where it was bare. Found on this repository: `::read(fd, ...)`
inside `SystemFiles::read` counted as a call of the method. A store built
under version 2 is built again on its next use.

On this repository (the CLI with `XDG_CACHE_HOME=build/scratch/cache`, so
the session's own index is not rebuilt under it):
- `SessionLog::count callers`: 5 resolved (the real five), 5 by name, 12
  left out; it was 22 hits unmarked. Of the 5 by name, 2 are on chrono
  expressions and 3 are `_files.count(...)` and `_held.count(...)` in
  `fake_files.cpp`: a field declared with a trailing macro
  (`std::set<std::string> _held ARGUS_GUARDED_BY(_mutex);`) is not
  indexed as a field at all (`find FakeFiles::_files` finds nothing), so
  its type is not known. A finding in the C++ walk, not mended.
- `Indexer::refresh callers` under `tools/`: 1 resolved, 8 left out.
- `SystemFiles::read callers`: none resolved, 8 through a base (the calls
  on a `port::Files&`), 8 by name, 6 left out. `Files::read callers`: those
  8 resolved. By name there: a call on a temporary
  (`Markdown(source, out).read()`), on `world.files` (the Worlds disagree
  on the field's type, rightly), on a fixture's field inside `TEST_F`, and
  one in a C file of `third_party/` (a use in another language family
  could be ruled out; not done).
- `callees mcp_command`: `call` is `Tools::call`, `reset` is not defined
  in the index, `refresh` is the file's own.

Timed on Boost's headers (this Mac, release build, warm index of 16333
files, 7.2 million uses; the refresh alone is about 0.3 s of each):
`refs callers size` (517 definitions, so not judged) 0.44 s;
`basic_string::size` (39 resolved, 4111 by name, 3396 left out) 0.51 s;
`get` 0.62 s; `io_context::run` under `asio` 0.32 s; `shared_ptr::get`
(3 targets, 7670 calls judged) 2.04 s, the slowest found. Cold index of
the tree: 20.8 s. Nothing here needs mending before the Linux run; the
2 s case is where a verdict cache or a profile would go.

Follow-ups found, not
started: fields declared with a trailing macro; a temporary's type from
its constructor (`Type(...).name()`); ruling out a use in another language
family. As built, differing from the refinement below in: no verdict
cache; a typedef (an alias without `=`) is by name, not followed; an
unscoped name with more than 32 definitions judges nothing (locals left
out, the rest by name); N of 0 reads `no calls to X; M matched by name
only`; a use through a base of the target's type is its own group,
`through a base:`, between the resolved and those by name; a member
inherited and not declared again resolves to the base's, and one declared
again nearer hides it. The refinement:
- The store keeps no enclosing symbol for a use: take the innermost of the
  file's symbols whose span holds the line. A symbol's scope is its
  qualified name less its own `name` and the separator (not `last_part`,
  which a `TEST(A, B.c)` name breaks, and not the parent, which is the
  namespace for an out-of-line method). The scope of a use is the enclosing
  symbol's qualified name when that is a type or namespace, else its scope.
- Group the name's live definitions by qualified name. A group is a member
  when its kind is method or field, or its parent is a type other than an
  enum, or a type in the index has its scope as qualified name.
- One judgement of a type T against a member group with scope S, used by
  typed, by member and pointed once their receiver has a type, and by
  `this`/`self` (T is the use's scope, in full): S ends with T at a
  separator gives resolved, unless another definition of the name has a
  scope ending with T too, when reach decides (reaches only the target's
  type: resolved; only the other's: ruled out; both, neither or unknown: by
  name); T derives from S or S from T (the base and implements edges, depth
  8, base names as written matched by their last parts) gives resolved; T
  beginning `std`, a builtin, or a type in the index gives ruled out, an
  alias followed once (`using X = Y`); else by name. Qualified via V uses
  the same rivals rule.
- member or pointed on a target that is not a member: ruled out in the C
  family, by name elsewhere (`module.f()`).
- bare, not a member: among the namespace-level definitions of the name
  that the use's file reaches (itself included), those whose scope encloses
  the use most deeply win; all of them the target's gives resolved, none
  gives by name; with no enclosing one, all reached being the target's
  gives resolved, a mix by name, only others ruled out, none by name.
- Reach: built once for a query, only when a rule asks: every include and
  import edge resolved to files through a map from a file's base name, stem
  and (for `index`, `__init__`, `mod`) directory name, verified by
  `include_resolves`; for C the best of beside, exact from the root, then a
  path suffix; then the files reaching a definition's file are a reverse
  walk over integers, kept per file, at most 64 files a query (past that,
  unknown, so by name).
- Verdicts are cached by (form, via, scope), and for bare by file too.
- The answer: `N calls to X  (places)`, then `; M more matched by name
  only` (no "more" when N is 0), then `; K calls to other `name`s left
  out` ("references" for uses; locals count there). Resolved hits by file,
  then a line `matched by name only:` and those by file, so the budget
  drops them first. `hits` is N + M. A name with no definition keeps
  today's heading and lists everything, by name. An unscoped name with
  several definitions: `N calls to open, which names 2 definitions`.
- Tests to write first, in the World of `refs_test.cpp`: the existing
  expectations change heading only (`5 calls to net::Session::open
  (net/session.h:5)`); new ones for a rival `io::File::open` typed and
  left out, a `std::set::count` typed and left out, a call on an `auto`
  local by name, a free `refresh` against a method `refresh`, a bare call
  inside the class and in a derived class, `this->`, a field receiver
  (`_session.open()`), a qualified rival, callees naming the resolved
  definition or `by name:` with candidates, and the cut dropping by-name
  hits first.

Later, not in this item: types of `auto` locals from their initialisers
(`auto x = Foo(...)`, `make_unique<Foo>`, a callee's return type from the
index), block scopes for locals, locals in the other languages.

Step 5, MCP, as built (217 tests then):
- `mcp/json`: by hand, depth 64, numbers kept as written, invalid UTF-8
  written as U+FFFD (`Json.*`, 6); `fuzz/fuzz_json.cpp` (round trip stable,
  one line), not yet run: no libFuzzer on this Mac.
- `port/stream.h`, `system::StdioStream`, `test::FakeStream`. Reading the
  next request has no deadline: it is the session (Law 2's exemption,
  Decisions).
- `mcp/server`: initialize (2025-06-18, 2025-03-26, 2024-11-05), ping,
  tools/list, tools/call, notifications ignored, -32700, -32600 (batches
  too), -32601, -32602; 1 MiB a message (`McpServer.*`, 7).
- `mcp/tools`: map, find, show, refs, grep over the queries, paths from the
  session's directory, unknown arguments refused before the index is
  touched, a stale index said first (`McpTools.*`, 5). tools/list is 3,501
  bytes, under 900 tokens.
- `argus mcp` in the root; refresh before each call, fold after each
  answer. IocCheck forbids stdin, stdout, std::cin and std::cout outside the
  root and adapters.
- Left for the release: `cmake --install`, registration at user scope, and
  Tom's routing block in `CLAUDE.local.md` and his no-grep hook naming
  argus.

The status line, as built (229 tests; 12 new, `Usage.*` and `StatusLine.*`,
in `usage_test.cpp`):
- `mcp/usage.h`: `SessionLog` writes `<store>/sessions/<pid>` (parent,
  started, day, today, total, ended) at start, after each call and at the
  end, and removes earlier days' records at start; `read_usage` takes the
  live record whose parent is the nearest of the caller's ancestors, the
  later started on a tie, and sums today's calls.
- `mcp/status_line.h`: reads Claude Code's input, the branch from
  `.git/HEAD`, and prints the two lines (README, "Status line").
- Ports: `Clock::utc_offset` (for the local day), `Environment::process_id`
  and `ancestors` (sysctl on macOS, `/proc/<pid>/stat` on Linux; only the
  macOS path has run).
- `argus statusline`: about 16 ms a run here; writes nothing, and with
  no index creates nothing. `.claude/settings.local.json` here points the
  status line at the build tree's binary. Tom saw it serving after his
  restart.

Scratch tools: `build/scratch/parse_tree <dir> [file-suffix]` parses a tree
and prints counts, time and one file's outline; `build/scratch/seg_size
<dir>` builds one segment of a tree's C family and prints its sections'
sizes; `build/scratch/tree_time <file>` times a raw tree-sitter parse;
`build/scratch/tree <file>` dumps a C++ file's tree. They link
`build/release`'s libraries and are rebuilt by hand (`clang++ -std=c++20 -O2
-I. ...`). The downloaded upstream trees are in `build/fetch/` (scratch;
their `queries/tags.scm` were a reference for the definition tables).

Follow-ups, not now: the stats spread over the executor; postings
compression; a large cold build published in several segments; the Store
and parsers kept across MCP calls. A command-line run stats every file and
so cannot meet the design's latency targets on a tree as large as Boost;
the MCP session's watcher (step 6) spares the stats. Claude Code's Edit
asks for a Read first and `show` does not count, so before an edit `show`'s
text is paid for twice: `find` and `map` give the span for a ranged Read.

## Step 4, structure, and step 7, the other languages (2026-12-30)

199 tests on macOS (AppleClang 17, Release, warnings as errors), up from
115. On Linux (corvus-jupiter, GCC, aarch64) 197 of 197: everything but the
structure version's two tests, which run with step 5's Linux run.
`fuzz_structure` (81783 runs) and `fuzz_regex` (129329) ran 600 s each
without a crash; on neptune `fuzz_store` ran 32.8 million inputs and
`fuzz_outline` 3.0 million, 600 s each, without a crash. The Linux runs
found the `<<` crash (a MISSING identifier of no bytes from the grammars'
error recovery, now ignored by the walk: `Lang.AnOccurrenceIsOnALineAndNamed`)
and a `-Wshadow` fault clang forgave. UBSan reports a call through a
mistyped function pointer inside vendored tree-sitter (`parser.c:380`, the
external scanner's `create`): not ours, not changeable.

- `lang/parser.h`: one tree-sitter parser per `Parser`, walking the C
  family's tree into `core::Symbol`s, doc comments included (`lang_test`).
- The segment's sections 5 (symbols, 52-byte records by file) and 6 (names,
  folded order, exact and prefix lookup), checked at parse, carried by
  compaction, walked by the fuzz probe.
- The indexer reads, hashes, takes trigrams and parses on the executor's
  workers (`Executor::run_each`; the root gives each worker its own
  `Parser`); stat stays on the caller. Boost's headers cold: 16333 files in
  14.5 s (74 s serial), 1.9 GB peak, since everything waits for the one
  publish; warm 0.3 s, 158 MB (the scratch cache `build/scratch/bench-cache`; its
  332 MB store was removed by `gc <root>` on 2026-12-30).
- `map <file>` (`query/map.h`): spans and signatures indented by nesting;
  over the budget it keeps the outer levels that fit.
- `map <directory>`, and `map` alone (the current directory; at the root,
  the project), seven tests: a heading of files by language and symbols,
  then the tree, subdirectories first, each with its file count and each
  file with its language and symbol count, both with up to four principal
  symbols: outermost definitions (through namespaces; not methods, fields,
  headings, impls or modules), types first, then functions, then values,
  and within a tier by the live files that use the name. Over the budget
  it gives up the deepest files, then the rest of the files, then the
  deepest directories, and never the last level, which is cut in order.
  This tree on budget 300 names `argus/` by `Language, SymbolKind,
  Snapshot, Files`; T.O.M.S's 347 files map in 0.07 s warm.
- `refs callees <name>` (`Refs.ListsCallees`): per definition of the name,
  the names called inside its span, once each with their lines, and where
  each is defined (the first definition and a count of the rest, or "not
  defined in the index"); `--path` narrows the definitions.
- `status` counts the live structure (`Status.CountsTheLiveStructure`):
  `structure: 5395 definitions, 70524 uses of names (10462 calls)` here.
- `find` (`query/find.h`, and the verb with `--kind`, `--lang`, `--path`,
  `--budget`): whole names ignoring case, else prefixes, else close
  matches; `name*` asks for the prefix; `Scope::name` or `a.b` narrows by
  the qualified name; files of that name follow.

- `show` (`query/show.h`, four tests, and the verb with `--path` and
  `--budget`): a name shows each whole-name definition's source with the
  comments above it, bodies first; `path:line` or `path:first-last` (given
  from the current directory) shows those lines and names the innermost
  definition holding them; over the budget it cuts at a line and counts
  the lines left out.
- Grep labels each hit with the innermost definition holding it
  (`query::enclosing_label`, for `refs` too): its qualified name less its
  namespaces, in a column padded to the file's widest label; a definition
  holds the lines after its first, and a namespace labels nothing.
- The Markdown and CMake outlines, by hand (`lang/outline.h`, five tests,
  and `fuzz/fuzz_outline.cpp` over `probe_outlines`; not yet fuzzed):
  ATX and setext headings, each a section to the next heading of its level
  or higher, skipping front matter and fenced code; CMake functions and
  macros to their end, targets (`add_library`, `add_executable`,
  `add_custom_target`) and options, through quotes, brackets and comments.
  `map`, `find`, `show` and grep labels take them as they come. The
  segment format went to version 3 for them. `Lang.NoGrammarGivesNoStructure`
  asked that Markdown have no structure, true only before the outline;
  its line now asks it of YAML.
- A C++ body a macro names (`TEST(Session, OpensOnce) { ... }`: no return
  type, a name of capitals) is called by the whole call, so grep labels
  and `map` read `TEST(Session, OpensOnce)`, and found by its last
  argument (`find OpensOnce`); `Lang.MacroMadeDefinitions`. The segment
  format is version 4 for it. 151 tests pass.
- The occurrence table: the C family's walk fills `Structure::occurrences`
  with every identifier but each definition's own name, a call where it is
  what a call calls (through `.`, `->`, `::` and template arguments)
  (`Lang.Occurrences`). Segment sections 7 (each distinct name, folded
  order, its run's offset and count) and 8 (the runs: varint file and line
  deltas, the call bit low), checked at parse, runs checked as read,
  carried by compaction, probed; segment version 5 (three segment tests,
  `Store.CompactionKeepsTheReferences`). Boost's headers: 7.6 million
  occurrences (648 thousand calls), the serial parse 74 s to 80 s; as one
  segment 166 MB for 146 MB of source, the references 1.8 MB of table and
  15.3 MB of runs, about two bytes each; the strings (66 MB) and trigram
  postings (51 MB) are the large parts.
- `refs` (`query/refs.h`, five tests, and the verb `argus refs
  [callers] [--path p] [--budget n] <name>`): the uses of the name's last
  part (`query::last_part`) in live files, or only calls, grouped by path
  and laid out as grep's hits, a line once however many it holds. The
  heading says "matched by name", names the definition when exactly one
  has the name (case included), and counts the others when a scoped
  target leaves some out.
- `refs implementations <name>` (`Refs.ListsImplementations`): base and
  implements edges whose target's last part is the name (when both are
  scoped, one ends with the other at a separator), by file as `line
  qualified  signature`, from the index alone. `refs includes <path>`
  (`Refs.ListsWhatIncludesAFile`): each include or import edge of a live
  file that `query::include_resolves` (`Refs.ResolvesIncludesByPath`, 34
  cases) takes to the path, `path:line  target as written`; the path is
  given from the cwd. `RefsKind` replaced the callers and callees flags.
- Every structured language's walk (`lang/walk.h`: `Walk` and a `Grammar`
  of identifiers, doc comments and call climbs each; `c_family.cpp`,
  `script.cpp` for JavaScript, TypeScript and TSX, `rust.cpp`,
  `python.cpp`, `shell.cpp`; `parser.cpp` only dispatches): definitions
  and occurrences, five tests (`Lang.JavaScriptDefinitions`,
  `TypeScriptDefinitions`, `RustDefinitions`, `PythonDefinitions`,
  `ShellDefinitions`), each shown to fail with its rule broken. A
  definition's occurrences run from its `top` (export, attributes,
  decorators), but its own name is skipped only inside its node, so
  `@size.setter` is a use of `size`. `Lang.StructureProbeHolds` holds
  `probe_structure` (spans, signature bound, parents, occurrence lines and
  enclosing symbols) on hostile input; it made the Rust `macro_rules!`
  signature go through `one_line`, so it keeps the bound.
- `gc` (`store/gc.h`, seven tests, and the verb `argus gc [root...]`):
  each store directory (16 hex) under its own lock with a 1 s deadline,
  removed when its root file is missing, names a directory that is gone,
  hashes elsewhere, or its `used` stamp is over 30 days old; a store with
  no stamp is stamped and kept. Every command that opens a store stamps it
  (`Store::note_use`, written at most once a day, the wall clock from the
  root's `SystemClock`). Given roots, gc removes their stores and no others,
  naming any with no index. A busy store is left and named, anything else
  in the cache untouched. Each new rule was shown to fail with it broken. A
  named path resolves as a command run there would: links through the new
  `Files::real_path` (`realpath(3)`; `System.RealPathResolvesLinks`), then
  the nearest `.git` (`Gc.ForgetsTheRootAPathLeadsTo`). 176 tests.

- Segment section 9, the relations (segment version 6;
  `Segment.RelationsRoundTripFileByFile`, `Segment.RefusesForgedRelations`,
  each check shown to fail with it broken): per edge 24 bytes (file, from
  symbol or all ones, target string, line, kind), by file then line, all
  checked at parse. The writer drops an edge with no target or line, or
  from a symbol it dropped; the indexer passes `Structure::relations` and
  compaction carries them (`file_relations`, `Store.CompactionKeepsTheRelations`);
  the store probe reads them. Every walk fills them, through `Walk::relate`
  (the `Lang.*Relations` tests; the structure probe checks each edge is on a
  line, named, and inside the symbol it is from):
  - C and C++: each `#include` at file scope without quotes or brackets; each
    base of a named class or struct as written, less a trailing template
    argument list.
  - JavaScript and TypeScript: each `import` and `export ... from` source,
    TypeScript's `import x = require()`, and a `require` of a literal in a
    declaration; `extends` (a named base only) and `implements` of classes,
    `extends` of interfaces, without type arguments.
  - Rust: each path a `use` brings in, in full (lists expanded, aliases
    dropped, a glob naming its module); `mod x;` without a body includes
    `x`; `impl Trait for Type` is an `implements` edge from the impl.
  - Python: every `import` and `from` module anywhere in the file (not
    `__future__`); each class base as written, a subscripted one by its
    value.
  - Shell: `source` and `.` anywhere, as an include of the path as written,
    unquoted.

- The structure version: `core::structure_version` (1) is written in the
  manifest (format 2, `structure <n>` after the header); a manifest of
  another refuses to parse, so the store is rebuilt cold
  (`Store.AnotherStructureVersionIsBuiltAgain`, `Manifest.*` extended; both
  shown to fail with the check removed). `Lang.TheStructureVersionPinsTheWalks`
  hashes the walks' output on one sample per language and pins it beside the
  version, so a walk change fails until the version is raised. Found when
  `refs includes` saw 2 of the 9 includers of `core/model.h` from a store
  built before the walks gave relations.

## Step 3, full-text search (2026-12-30)

115 tests on macOS (AppleClang 17, Release, warnings as errors) and on Linux
(corvus-mars, GCC, `tools/ci.sh release`), up from 64. The Linux run of
steps 1 to 3 found two faults clang forgave: `std::exchange` without
`<utility>`, and designated initialisers leaving out members without a
default (`-Wmissing-field-initializers`); the members now have `{}`.

- The trigram section in the segment (ASCII-folded, never across a line
  break) and the hand-written regular expression engine: a parser, a Cox
  planner to trigram queries, a Pike VM, and a required-string prefilter
  that skips a line before the machine runs. `fuzz/fuzz_regex`.
- `query/grep` and `argus grep` (`-i`, `-F`, `-C`, `--lang`, paths and
  globs, the token budget); shown lines are UTF-8 with stray bytes as
  `\xNN`, cut at 240 bytes.
- Tom's rulings: binary is a NUL in the first block only; a build-named
  directory (`build`, `out`, `dist`, `target`) is skipped in a walk only
  when it holds a marker (`CMakeCache.txt`, `build.ninja`, `.ninja_log`,
  `CACHEDIR.TAG`).
- `Store::snapshot()` keeps what it last opened while the manifest is
  unchanged: the warm Boost refresh fell from 3.3 s to 1.2 s.
- Against rg on Boost (86195 files, walked; `build/bench/compare.sh`, best
  of three): every count equals rg's less the dependency directories the
  design skips; answers about 3 KB against rg's 92 KB to 21 MB; 1.6 to
  2.4 s against 1.8 to 2.2 s at load 9 to 21. Cold index 79 s, 4.4 GB
  resident; warm refresh 1.6 s.

## Step 1, the skeleton (2026-12-29)

- tree-sitter 0.27.3 and seven grammars vendored in `third_party/`, built as
  two static libraries without Argus's warnings.
- CMake at 0.1.0 with `ARGUS_BUILD_TESTING`, `ARGUS_BUILD_FUZZING`,
  `ARGUS_WARNINGS_AS_ERRORS`, `ARGUS_SANITIZE`; the version header.
- `argus/core/`: the model, text helpers (content hash, binary detection,
  lines), the budgeted answer, the annotated mutex.
- `argus/port/`: Files, Clock, Process, Watcher, Environment, Executor, Log.
  `argus/system/`: their real adapters but the watcher, which is step 6's.
  `argus/test/fakes/`: a fake for each.
- `tools/argus.cpp`, the composition root; `argus --version`.
- The IoC check (`IocCheck`, two tests), modelled on Lugh's.
- `CLAUDE.md`, `README.md`, `CONTRIBUTING.md`, `docs/principles-and-laws.md`,
  `tools/ci.sh` and the hosted CI set (ci, codeql, dependabot) cut from
  Dannan's. `git init` on `develop`; nothing committed.
- Gate: `argus_tests` 16 of 16 on macOS (AppleClang 17, `-Wthread-safety`,
  warnings as errors); `tools/ci.sh check` clean. Linux passed with step 3.
- Found on the way: the content hash's final mix multiplied by zero, so every
  hash was 0; the test caught it.

## Step 2, the file set and the store (2026-12-29)

64 tests on macOS (AppleClang 17, Release, warnings as errors), up from 16;
Linux passed with step 3.

- `core/classify`: language from the file name, extension or `#!` line
  (`env` and its flags understood); `.h` is C++ when the repository holds
  C++ source. File kinds `text`, `structured`, `binary`, `too_large`,
  `deleted`.
- `index/file_set`: the root (nearest `.git`, a worktree's file included),
  the file set from `git ls-files -z --cached --others --exclude-standard`,
  the walk of a tree that is not a repository (or when git cannot answer)
  less the built-in build and dependency directories, exclusions by whole
  path components, the file-count bound with advice on narrowing.
- `index/config`, `index/locations`: `config.yaml` by yaml-cpp, the XDG
  cache and configuration paths.
- `index/indexer`: stat first, then read and hash what changed outside the
  lock, then publish only what still differs under it; removals as
  tombstones.
- `store/segment`: format v1 (header, section table, strings, file table),
  a bounded reader that refuses forged bounds, truncations and changed
  bytes. `store/store`: the manifest, the lock, publish with the loser
  finding the work done, a store in another format read as empty and
  replaced whole, compaction and orphan removal. `store/probe` and
  `fuzz/fuzz_store`.
- `query/status` and `argus status`: on this repository, 203 files in
  0.7 s cold and 38 ms with nothing changed.

## Concept search (Tom's item 4), done 2026-12-30

`find --about <words>` (MCP `about`): terms from every text file's bytes
(`argus/text/terms.h`: splitting, stop words, a light stemmer), three
segment sections (terms, runs, lengths), BM25 over definitions and the
file text outside them (names 8, doc spans 3, scopes 2, the rest 1), the
share of words held, weak hits under 3/10 of the best counted and not
listed; a bare name that finds nothing falls through to words; `find
--kind` or `--path` with no name lists. 8 `FindWords.*` tests, seen failing
first. Boost's headers (16,333 files): cold index 20.1 s, segment 195.2 MB
(+8.2%), cold peak 3.37 GB (terms 0.45 GB of it), by-words queries 0.28 to
0.33 s warm. Gate: macOS 294 of 294; Linux (corvus-jupiter, g++) 294 of
294, `fuzz_store` 23,363,325 runs in 601 s, no crash.

## The rename to Argus and a flat index format, done 2026-12-30

Tom's: CodeScan became Argus (folder, namespace, binary, macros, cache
directory), and the format keeps only its current version: manifest,
segment and structure versions reset to 1. The segment magic, eight bytes,
is `ARGUSIDX` (the plain rename gave five and broke every segment read,
caught by 30 failing tests). Gate: macOS 306 of 306.

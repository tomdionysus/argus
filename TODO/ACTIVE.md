# Argus: the plan

## Resume here

The design is in `TODO/2026-12-29-design.md`. Tom asked for autonomous
development towards an installable release (2026-12-29) and confirmed the
iteration cycle (Decisions); questions go to him interactively.

State (2026-12-31):
- 0.1.10 is tagged (f8fba94, 422 tests), pushed and installed from a clean
  clone, for Macha's wrong `Rig` answer (Decisions). Benchmark on the tag,
  bench/results/0.1.10.md, with AthenaSIP 3 added (one type name in
  several files; the LDC asked; wrong on 0.1.9): 23 lookups, 16 right, 3
  partial, 4 missed, 0 wrong. On the install the servers' upgrade checks
  ran with the benchmark: 22 processes at most, 11 after (item 2).
- Tom approved 0.2.0 ("One 0.2.0", relayed by the LDC, 2026-12-31): the
  root design below, with the allow-list condition, plus everything else
  planned. Its tag is Tom's yes for the minor. Rerun the benchmark at 0.2.0
  with a lookup on a root other than the session's. The `allow:` and
  `trees:` lines Tom would add to config.yaml go in the release notes;
  Argus does not write them.
- Built and committed on develop (2026-12-31; not yet tagged,
  0.2.0): the root argument and `allow:`/`trees:`, 447 tests
  (25 new: Config 2, ResolveRoot 9, ReadHead 5, Roots 5, McpTools 4).
  `index::resolve_root` and `read_head` (argus/index/root.h),
  `mcp::Roots` (four other roots open, LRU), `mcp::Open` in place of
  Refresh for Tools, `ToolResult.root` into the call log, `--root` on the
  six verbs (taken in main before the verb reads its arguments). Tried
  by hand against macha with a scratch config under build/roottry: by
  path, by tree name, refusals, the call log. Left: the benchmark lookup
  on another root (at the tag), then the rest of item 2.
- Since then on develop, 459 tests: every (b) item of item 2 is built
  (constructor calls from initialisers, make_unique/make_shared and
  conditional locals, test macros with a string as definitions), and five
  small items (paths matching no file, one-sided -A and -B, a line's
  count of uses, overloads named once, brief's callers outside the
  tests); see item 1's list. The bounded upgrade checks are built (459
  tests). Next: (c), then (d), then the tag.
- Who waits: nobody. The retests (item 1) are filed.
Next, in order:
1. The 0.1.9 retests (2026-12-31). Fixed and confirmed: Nightcap 65 and
   66; Tir ML split_words; tomcully.com's three (b) cases; Dagda's capture
   and return chains; Dannan's member chains; Forest Quest 1, 5, 6, 7, 9 and
   Felled::restore; Ilmarinen's grep options. Macha's LiveApi::handle came
   from its server before the move; the 0.1.9 CLI resolves service.cpp:271.
   Two servers (Ilmarinen's, Dagda's) run a build older than the idle
   tick, so they move only after their session's next calls: no hang.
   WRONG, fixed and released in 0.1.10 (422 tests): a field's type was read from the
   first type of the name in any file, so each test's anonymous-namespace
   `struct Rig { X api; }` took one file's X (Macha: test_live_channels_
   api.cpp:92 and test_recordings_api.cpp:134 resolved to LiveApi::handle).
   The use's own file's type is meant; failing that, all must agree.
   `Refs.AFieldIsReadFromItsOwnFilesType`. Benchmark unchanged, 0 wrong.
   The (b) items, all built on develop (451 tests), each checked on the
   reporter's tree with the built binary:
   - `auto x = std::make_unique<T>(...)`, `make_shared<T>` and kin type x
     as the smart pointer (tomcully.com redis_store_test.cpp:115 resolves).
   - `auto& h = c ? b : a;` takes the arms' chain when both agree (Dannan
     net_client_test.cpp:426, :427 resolve).
   - Declarators with call or lambda arguments, or several: the walker
     already typed them. Macha's `off.handle` (test_live_channels_api.cpp
     :491) failed because `MACHA_FAST_TEST("suite", name) { }` was no
     definition at all: tree-sitter reads a call and a bare block, so the
     block's locals were never tracked and its tests were missing from
     map. Such a call with its block is now one definition, named by its
     last plain argument or its string; :491 resolves and the tests are
     in the map.
   - Constructor calls from member and base initialisers (Macha
     service.cpp:60, test_support.hpp:488): an initialiser's name is a
     call, a call reaching a class is a call of its constructor, and a
     field held by value has its initialisers counted. Both found,
     nothing else. Not done: `T t(x);` declarations as constructor calls.
   Open, small:
   - Built (452 tests): grep and refs that find nothing name the `path`
     filters no file matches, `no matches; no file matches src/router*`
     (Ilmarinen, 2026-12-31).
   - Built (454 tests): a refs line holding more than one use ends
     `(2 calls)`, so the heading's count adds up from what is shown
     (tomcully.com: "3 more matched by name only" over two lines). brief's
     `connect 4, 5` for three calls has the same gap, left as it is.
   - Built (455 tests): a call of merged overloads names each overload
     once, in the use's file, else a source file ahead of a header, so
     "and n more" counts overloads (Tir ML: "..., and 4 more" for 3).
   - Built (453 tests): grep `-A n` and `-B n` are one-sided, as grep's
     are, each in place of `-C` on its side (Dagda). The MCP tool keeps
     `context` alone.
   - Built (456 tests): brief's head reads `callers outside the tests:`
     when the tests have calls, so its count is not read against refs'
     (Forest Quest; Macha at 0.1.6).
   - A grep or refs answer names neither the root it read nor its HEAD, so
     a line from the main checkout passes for a worktree's (Ilmarinen; the
     root argument, 0.2.0, closes the cause).
   - A member of a type outside the index (`context.stop()`, an
     io_context) is "left out", not "by name only" (Dannan): (c).
2. 0.2.0, in order: the root argument and `allow:` (the design below),
   then `trees:` (both built, above); the open (b) and small items of
   item 1, with Macha's initialiser-list constructor calls; the upgrade
   checks bounded (below); then (c), (d).
   - Built (459 tests): the upgrade checks are bounded, as below
     (Upgrade.ServersCheckOneAtATime, TheVersionIsAskedOnceForAllServers,
     AHolderThatDiesHoldsNothing; each seen failing against a sabotaged
     lock or record). A check that misses the lock in two seconds gives
     way until the next answer or idle tick. Measure at the tag: servers
     before and after, and the peak, with the benchmark's process watch.
   - Upgrade checks (the LDC, 0.1.10): every server checks a new binary
     at once (`--version`, then `index --background` on its root), so 10
     servers made 22 processes. Bound it so the peak does not grow with
     the sessions: one check at a time across servers, under a lock in the
     cache directory (the store's lock primitive), with the `--version`
     answer kept there by the binary's identity so the rest skip it; each
     root's index still runs, one after another. The lock is flock on an
     open file, as the store's writer lock is (system_files.cpp), released
     when its holder dies; never a lockfile's existence (the LDC's
     condition). Tests with the fakes: N servers, at most one child at a
     time; a holder that dies while holding, and the next server goes on.
Small, filed: a C++ function-pointer parameter `void (*cb)()` reads bare,
not local; a stray `0b06e7212413448f` directory in `~/.cache/argus`
(see what gc says of it). From the 0.1.8 usage notes:
the CLI takes `--context` as the MCP tool names it, beside `-C` (Dagda),
and grep `-A`/`-B` (Forest Quest); show on a miss lists the three nearest
names inline (Dagda, with 39); show cuts short without `--budget` and a
bare file path fails (Forest Quest); map at budget 500 shows one line of
model.cpp (Tir ML, repeat, (f)); `--about` weighing what computes sizes
(Tir ML, (d)).

New reports filed, not in 0.1.7: Forest Quest 2 (find's "1 file" count
against 5 listed), 3 (LLMS.yaml `path` as a list), 4 (name-only across
languages and arity, with (c)), 5-9 and 10-15 (C++ and TS resolution, (b));
Tir ML bug 2 (overloads: now said merged in 0.1.8; split by arity with (b)),
Search implementations labelled by name though resolved (with 44), map small
budget (f), a long hit naming its best lines, one-line nearest names on a
miss (39); Tenkai: find lists a "files" section repeating the headings;
Dannan 5 (indirect implementations "through WorldClock", qualified bases
resolved, with 44), 6 (ranking, (d)); Dagda: dependency roots (e, with the
root argument), code before prose in about (d), the code/prose split of a
count; Ilmarinen: generic hook type argument (b), `--rev` (history), a
sibling root (the root argument).
Then the benchmark (I1): about 20 real lookups against grep plus Read,
giving time, bytes and tokens, and whether each was right. It goes with
every tag, together with the process watch.
Small items that may ride along: each session's
`calls/statusline-<session>.lock` is never removed; `gc` (or the call
log's rotation) should remove those of sessions gone. Tenkai's other
0.1.5 cases sit in (b)
(blit callers), (c) (addAsset's tests, Scene with path, as 63), (d) (find
about ranks the TODO markdown first) and the map budget fill (map lib is
one line). After an upgrade `argus index` says "0
indexed" when an earlier query has already rebuilt the store, and should
say so (Dannan). A callee whose own type is unindexed reads "through a
base:" although the definition listed is an override; it should read
"overrides in the index; the callee's type is outside it" (Dagda).
62 (AthenaSIP, again in its 0.1.5 usage note): `grep -l` (files only,
each with its count of matching lines) for "which files mention X" in a
few tokens; today `-l` is refused. Small.
66 (Nightcap): `static_cast` (and the other casts, `sizeof`, `alignof`,
`decltype`, `typeid`) is listed among brief's callees as "not defined in
the index". They are not calls: leave them out. Small, may ride along.

The 0.2.0 design, approved by Tom (2026-12-31):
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

The backlog by theme, from before 0.1.7 (item 1 is now built, see
"Resume here"):
1. The root argument on every tool and verb (Tom: "Both"; then a
   configured list of extra trees). It is a minor version (0.2.0), so it
   goes to Tom first through the LDC as a few lines of design with the
   version number. It ships with the root and HEAD on answers only when
   they differ (Decisions). It closes theme (e) in part, 53 and Macha's
   gap report.
2. Call resolution (b): shared_ptr and unique_ptr, auto and self,
   returned references (Dannan's `gate_of(x).close()` and `end_waits`,
   node.cpp 1653 and 1663), member chains, typed TS fields, parameters and
   `new` locals, inferred returns, field writes, and sibling members to
   out-of-line definitions. Cases 35, 38 (chain), 41, 46, 47.
   And 70 (Forest Quest, 0.1.6): `refs callers Groundkeeper::tend` has
   digests.h:4421 `for (const auto& keeper : keepers) keeper->tend(spots);`
   only by name: a range-for variable over a vector of unique_ptr, through
   `->`.
   And 72 (Dannan, 0.1.6): `owner.agreement->stop()` where `Owner owner;`
   is a local struct whose member is `std::unique_ptr<Agreement>`
   (agree_stop_test.cpp 54, 68, 71, 74, 86) is name-only, so brief says
   Agreement::stop has no tests; a member chain through a smart pointer.
   And tomcully.com (0.1.6): calls through `auto self = shared_from_this()`
   (and init-captures of it), `self->_repository->apply(...)`, 17 in
   library.cpp, all name-only, so `brief Repository::apply` shows no
   callers; also `Accounts::_sign_in_checked`, `Store::unlock`. The type of
   `self`, then member access through it.
   And Macha (0.1.6): `services_->live_api().handle(request)` (a returned
   reference, chained) name-only.
   And 65 (Nightcap): a local with an explicit type and direct
   initialisation, `Reader in(bytes);` (player_bytes.cpp:180), leaves
   `in.number()` and the rest name-only between Writer and Reader. Check
   first whether tree-sitter reads it as a function declarator.
3. The name-only rules (c), under the LDC's ruling (Decisions):
   - a receiver of a type outside the index is "outside the index:
     <type>", counted apart (Dagda's OrderedWaits::wait 388 and 417 are on
     `dannan::sched::ClassWaits`);
   - matches come from the same language only, so the C++ calls drawn
     into Keeper.tend go;
   - never from prod into tests, and only callables for a call;
   - std callees are folded.
   With it goes 59 (Forest Quest): `refs callers
   forestquest::game::Felled::restore --budget 400` spends the budget on
   TS and canvas `context.restore()` lines, and hides the two C++ callers
   (game_villagers_stores_test.cpp:1077, digests.h:1919) in "159 more".
   Name-only matches in the target's language should come first, and
   receivers known to be other types last or ruled out.
   And 63 (Nightcap): `brief Standing path=["common/types.ts"]` merges
   three same-named TS interfaces (two file-local, in BuildView.ts and
   TownPreview.ts) and credits their uses to the exported one. path must
   pick the definition; its uses are the files importing it (Streets.ts:9)
   and its own; the others' uses are left out and counted. TS has no
   Scope::name, so path is the only chooser; refs needs a way to choose
   its target too (today its path narrows only the uses).
   And Macha (0.1.6): name-only candidates with the wrong argument count
   (`empty.handle()` against a one-argument `LiveApi::handle`) dropped or
   ranked last; and brief's "callers" leaves tests out while refs counts
   them: brief should say "no calls outside tests".
   And 60 (Ilmarinen): with name-only matches the headline must not open
   "no references" (read as none when deciding a deletion): "0 resolved,
   1 possible". The TS receiver `const api = useApi<IlmarinenApi>()`
   should type from the explicit type argument, under (b).
4. Ranking (d), with I5: markdown ranked over code, and case-folded
   matches unsaid. Cases 42, 45, and 57 (AthenaSIP: `find --about "e2e
   trunk focus conference"` ranks phone.py `tap()` over trunk.sh; a query
   word in the path or file name should weigh more than one in a comment).
   Also 58 (AthenaSIP: `find api --lang shell` should give exact case
   first, then callables before variables).
5. The rest of the open cases:
   - 34: minified vendored JS.
   - 36: function-local statics.
   - 38 and 51: test macros as kind test; `Suite.Name` resolves to
     TEST, TEST_F and TEST_P.
   - 39: close matches labelled as guesses; `refs --kind`.
   - Ilmarinen (0.1.6): find --about cannot say "no strong match"; a weak
     mark on a top hit that matches few query words (with (d)).
   - tomcully.com (0.1.6): `find kScript` close matches (39); assets/prism
     minified (34); brief callee noise (`base`, `open` to an enumerator, (c)).
   - AthenaSIP (0.1.6): 57, 58, 62 unchanged as expected; Lua outline.
   - 44: implementations "by name" for bases that resolve by scope.
   - 48: hits labelled with it()/describe() titles.
   - 52: `show <file>` from the first line (Forest Quest again on 0.1.6:
     `show forestquest/game/groundkeeper.h`).
   - Forest Quest and Dannan, 0.1.6: `grep "'held'" build` says "no
     matches", and MCP `find stop` with a path under git-ignored
     build/wt-row1 says "no definition named stop", neither saying the
     path is ignored and outside the index (with 54; the root argument
     closes the worktree half).
   - Dannan: `index` after an upgrade says "0 indexed", so whether the
     store was rebuilt is not told (the small item above).
   - 64 (Nightcap): refs on a CMake target (`nightcap_warnings`,
     `nightcap_node`) answers "no references" against 8 and 3 uses in
     `target_link_libraries` and `target_compile_options`. Index target
     uses in the `target_*` commands, or say CMake uses are not indexed.
   - Nightcap, still open: map's "402 more not shown" at budget 300 out
     of 394 files (the count is wrong); find `bottles` gives unrelated
     close matches (39).
   - 54: counts say when git-ignored text may hold more.
   - (f): refs Agreement::stop; brief's path in TS (12); Lua, YAML
     outlines; map budget fill; uses against lines (21, 27).
   - From the LDC's first list: 4, 8, 9 (a function passed as a value is
     no caller) and 5 (brief's hint for many definitions names `path`).
   - Ilmarinen: field reads as method uses; show of a markdown section
     by title; `history`.
   - Tir ML (usage note): `map` of a markdown file by heading, with line
     spans, so a doc's sections need no grep; installed headers outside
     the root (`/usr/include/dannan/json/json.h` on a build node) go with
     the configured extra trees after the root argument.
6. The improvement plan below (I2 to I8), then the Linux `fuzz_project`
   run (item 5 of Work).

Owed small items: `show path` of a missing file refuses with exit 2;
the
refresh line says "tracked and untracked, not ignored"; `readOnlyHint`;
`statusline` with no JSON says what it reads; `.yaml.example` by its
inner suffix; brief of a path points to map.

Who waits on what:
- The LDC has the 0.1.6 report; it waits on the benchmark, then the
  root-argument design.
- Tenkai retests 68 and 69 with 0.1.7; Dannan retests 71 and grep
  `--path`.
- The LDC has the figures on the upgrade's burst and the per-root build
  lock proposal (item 3); no answer yet.
- Every reporter waits on its retest of the groups above. Dannan retests
  (b), Dagda retests (c), Forest Quest 59 and Ilmarinen 60. Nightcap
  retests 63 to 66 and the map count. Ilmarinen (0.1.5 retest, answered):
  MCP map splitting `_x DANNAN_GUARDED_BY(m) = 0` fields is likely a
  stale server, to recheck after /mcp reconnect; wants answers to name
  the server's version (with 0.2.0's root note); map's budget fill (f)
  with await_shards.h at 300 as the test; 67: find --about lists a bare
  file line between symbol hits; check that it is a path hit and label it.
- Lugh's macro retest waits on Lugh opening, through the LDC.
- Tom: Q1 and Q5 (below) are still open, their recommendations standing.

## Improvement plan after 0.1.0 (2026-12-30; nothing started; the order is Tom's, given 2026-12-30)

The second trial ran the first trial's 25 queries on the build with
concept search and the project tier (306 tests), each beside the `rg`,
`find` and Read calls it replaces; outputs in `build/scratch/eval/`.
Argus's answers came to 29.6 KB against about 79 KB, with no wrong
answer, each call under 0.05 s. The first trial's five findings are all
mended. What is left is where an answer still costs a second call, where
`refs` says "by name only" of a call it could settle, and where the
words rank loosely. Each item below is test first, from the design text
it changes; the design text is written before the tests.

**I1. The trial as a gauge (`argus-bench`, brought forward from step
13).** Today the comparison is run by hand. A script under `tools/`
holding the questions, each as a Argus call and the standard calls it
replaces (with the Reads those need), printing the bytes of each and the
ratio, over this tree and two others (Dannan; Boost's headers). Every
item below is then measured before and after, and
`docs/measurements.md` holds the table. Reason for first: the principle
"the benchmark shows it" has no benchmark yet. Small.

**I2. `brief` of a type gives its members.** `brief Indexer` gives
`class Indexer` and its uses; what the type offers needs a `map` of the
header, a second call. Add a `members` section to a type's brief: its
public methods as signatures, a line each, the fields and the private
members counted; cut as the other sections are. The data is in the
index (the symbols whose parent is the type). Design: a paragraph in
"brief". No format change. Small.

**I3. `show` of a long definition gives its shape, not its first
lines.** `show Tools::call` (145 lines) at the default budget gives 30
lines and "113 more not shown", so the caller pays again, blind, for a
span or a larger budget. When a definition does not fit: its head (the
signature and comment), then its outline with line spans, then the
closing line naming the spans to ask for. For a type the outline is its
members, as `map` gives them. For a function it is the first line of
each statement at the top of its body, with its span (`184-205  if
(name == "map") {`), which needs the file parsed again when `show`
answers; the index holds no statements. Design question (Q1). Medium.

**I4. `refs`, receivers, second round.** The calls still "matched by
name only" that the trial showed, with the follow-ups already listed:
- a chain through a field: `w.indexer.refresh(...)`, where `w` is a
  local of a type whose field `indexer` has a declared type (15 real
  calls in `indexer_test.cpp` listed apart today);
- `auto` locals typed from their initialiser: a constructor call, or a
  call whose definition in the index declares its return type
  (`auto parent = world.environment.ancestors(...)`);
- a receiver whose type is known and not in the index (`std::vector`):
  the call is "not defined in the index", never matched to an unrelated
  definition by name (`parent.empty()` went to `SegmentWriter::empty`);
- fields declared with a trailing macro
  (`std::set<std::string> _held ARGUS_GUARDED_BY(_mutex);`), and a
  temporary's type from its constructor.
A new structure version (re-index). The gauge: the share of calls "by
name only" on this tree, Dannan and Boost, before and after. Medium to
large; the same code as the first round (`lang/walk.cpp`, `query/refs.cpp`).

**I5. Concept search, judged on a fixed set.** The weights and the floor
are still first values. First the set: about 30 word queries on this
tree and on Dannan, each with the definition a reader would want, scored
as found first, in the first three, or not listed; it runs in
`argus-bench`. Then, each change kept only if the score rises:
- the stemmer takes adverbs (`atomically` gave nothing where
  `write_atomic` is the answer): `-ly`, `-ally`;
- a constant's long string literal counts less than code and comments
  (the usage strings in `tools/argus.cpp` rank above the code that
  cuts an answer);
- a Markdown hit names the lines that hold the words, not the whole
  section under the top heading (`README.md:1-316`);
- the weights (8, 3, 2, 1) and the 3/10 floor, tuned on the set.
A change to the terms is a new segment or structure version (re-index).
Medium.

**I6. Small answers.**
- `map` of the project ends "155 more not shown" with every directory
  listed: say what they are ("155 files in the directories above not
  shown").
- `find --kind class` leaves out structs, so "the types under `port/`"
  is two kinds (11 against the 14 `rg` finds): a kind `type` covering
  class, struct, enum, union and alias.
- `show` and `grep` hits already carry `path:first-last`; say in the
  tool descriptions that a Read before an Edit needs only that span,
  since Claude Code's Edit wants a Read and `show` does not count.
Small.

**I7. The plan's larger levers, order unchanged after the above:** delta
reads (step 11: a span already shown is "unchanged" or a diff, the
largest saving left in a long session); the Store and parsers kept
across MCP calls; a cold build's memory (3.37 GB on Boost) and its
publication in segments; freshness by the watcher (step 6); `history`
(step 10); links between projects through LLMS.yaml (design text first).

**I8. Argus the obvious choice in Claude Code, without hooks (Tom,
2026-12-30).** Why basemind was passed over, as seen in these sessions:
its tools sat behind tool search, so the model had to load their schemas
before the first call; each call could ask for permission; its names were
modes of one tool (`mcp__plugin_basemind_basemind__code`), not questions;
a wrong or heavy answer, or a dropped daemon, sent the session back to `rg`
for good; and the long CLAUDE.md block and the no-grep hook pushed rather
than invited. The levers Claude Code documents (the guide agent's reading
of code.claude.com, 2026-12-30: MCP, permissions, sub-agents) and what
0.1.0 does with each:
- Server instructions load at session start, even with tool search on;
  the first 4,096 characters count. 0.1.0 sends none. Send a short block
  that opens with triggers, each a question and its tool: "who calls X"
  goes to `refs callers`; "where is X defined" to `find`; reading a file to
  find a function to `show`; before changing a definition, `brief`; text
  search to `grep`, which labels each hit. Then one line of live state
  (the root, files indexed, current). Test: the initialize result holds
  them under the limit, triggers first.
- Tools skip tool search with `alwaysLoad`: the server itself can set
  `_meta: {"anthropic/alwaysLoad": true}` on each tool (Claude Code
  2.1.285 or later), so even a plain `claude mcp add` loads them. 0.1.0
  relies on the README's `add-json` instead.
- Annotations: `readOnlyHint` lets Claude Code run the calls in parallel
  with other read-only calls, `idempotentHint` lets it repeat one after a
  dropped connection. 0.1.0 sets neither.
- Descriptions are what tool search and the model match: each opens with
  the question it answers and names the call it replaces ("instead of rg
  for a name, then reading each hit").
- Permission: `permissions.allow` with `mcp__argus__*`; annotations do
  not spare the prompt. A one-command setup (Q4) writes it with the
  registration.
- Sub-agents inherit MCP tools; whether they get server instructions is
  not documented, so each description must stand alone.
- Trust is kept, or the session leaves: the first call in a large tree
  must not stall (start indexing when the server starts, and answer a
  cold `grep` by scanning while the index builds); an error says how to
  fix it; every answer is right or says what it could not settle.
- Each answer ends, where it helps, with the next call in one line
  (`brief Indexer::refresh` for callers and tests), so that the tools
  teach themselves; measured for its cost against the budget.
- The gauge, with I1: `argus-bench adoption` reads the Claude Code
  transcripts on this Mac (`~/.claude/projects/*/*.jsonl`, never sent
  anywhere) and counts, per session, the code lookups made through Argus
  against `rg`, `grep`, `find` and Reads used to search; each lever is
  kept only if the share rises.
Small to medium; most of it is `mcp/` and the tool texts. Tests first:
the initialize result, the tools' `_meta` and annotations, the closing
hints.

Recommended order: I1 (with the adoption gauge), I8, I2, I3, I4, I5, I6
alongside, then I7 as planned. I8 second because a tool that is not
called saves nothing, and its first levers are small.
I1 first because it measures the rest; then I8 (above); I2 and I3 next because each
removes a second call from the commonest sequence (find, then read);
I4 before I5 because a wrong caller costs more than a loose ranking.

Questions for Tom, each with a recommendation:
- Q1 (I3): the outline of a long function, by parsing the file again
  when `show` answers (recommended: exact, no format change, a few
  milliseconds a call), or only the definitions nested in it, which the
  index already holds (cheaper, and says nothing of a plain long
  function).
- Q2 (I1): bring `argus-bench` forward from step 13 (recommended), or
  keep measuring by hand until the release.
- Q3: this plan before delta reads, the watcher and `history`
  (recommended: it mends what the trial showed), or those first.
- Q4 (I8): an `argus setup claude` verb that registers the server at user
  scope with `alwaysLoad` (through `claude mcp add-json`, not by editing
  `~/.claude.json`) and adds the allow rule, with `argus setup claude
  --remove` (recommended: one command, nothing to get wrong), or the
  README's steps only.
- Q5 (I8): live state in the server instructions, the root and its file
  count (recommended: about 100 characters, it shows the index exists), or
  a fixed text only.

### Follow-ups from the work completed on 2026-12-30 (none started)

- `brief`: an alias of a type in another scope (`using Files =
  port::Files`) counts as a second definition of the name; brief the
  type when every other definition is an alias of it.
- `refs` (beyond I4): a use in another language family is not ruled out;
  no verdict cache (`shared_ptr::get` on Boost, 7670 calls judged, takes
  2 s); a typedef without `=` is by name; overrides.
- Typing and scopes (beyond I4): block scopes for locals, locals in the
  other languages.
- Performance and store: the stats spread over the executor; postings
  compression; a large cold build published in several segments; the
  Store and parsers kept across MCP calls.
- The record of all of it is in `COMPLETED.md`, under the same date.

## Principles

- If an engineer cannot comfortably read an answer, the format has failed.
- An answer is smaller than the grep and Read calls it replaces, and the
  benchmark shows it.
- No daemon. If the session's process starts, every tool works.
- Never stale: an answer after an edit sees the edit.
- Argus reads. It writes nothing into a repository it indexes.

## Decisions

- 2026-12-31, the root argument's details, within the approved design:
  a root inside the session's own (its worktrees) is always taken, and
  `allow:` adds prefixes beyond it, so a list that leaves the session's
  tree out does not lock the session out of its own worktrees. With a
  root named, `path` filters are from that tree's top, since the session's
  directory is not in it. A tree by name is the directory it names, not
  the work tree above. `allow:` and `trees:` paths must be absolute; a
  tree's name holds no `/`. The call log records each call's root; the
  session log stays the status line's per-session count, which has no
  root to record. Why: each follows from the design and needs no
  question; none is a change of what Tom approved.
- 2026-12-31, no release for a small group of fixes (Tom: "Well, don't",
  on patches cut without fixing many issues). A release is cut only when a
  whole group lands (the benchmark; (b)), or for a regression or hang in an
  installed tag. Everything else gathers on develop. Why: each release
  moves every server and costs a round of retests while the reported
  issues barely move.
- 2026-12-31, a wrong answer in an installed tag is released at once,
  like a regression or a hang (Tom: "Cut 0.1.10 now", for Macha's `Rig`
  field types). Why: the sessions act on "resolved" as sure, so a wrong
  one costs more than a miss.
- 2026-12-31, 0.2.0 is approved (Tom: "One 0.2.0", relayed by the LDC):
  the root argument with the allow-list condition (6454ee4), then
  `trees:`, and everything else planned, in one minor. Its tag is his yes;
  patches stay under the standing yes. config.yaml stays his: the lines
  to add go in the release notes.
- 2026-12-31, the store is keyed by the release as well as the structure
  version (Tom: "Key by release"). Why: a walk change shipped without a
  structure raise left Tenkai 68 wrong on 0.1.7; keying by release makes
  that impossible, for one background rebuild per tree per release.
- 2026-12-31, the benchmark comes before (b) (Tom: "Benchmark first").
  Why: (b) and everything after it is then measured against a fixed
  baseline of the sessions' own lookups.
- 2026-12-30, the agents' agreement (Tom: "worth coming to an agreement
  with the agents" on what Argus can realistically do). Proposed through
  the LDC, agreed by all ten sessions with the LDC's rulings, recorded in
  the README's "What the answers mean". Map, show, find by name and grep
  are exact; resolved references are trusted, and a wrong one is rank (a);
  name-only is possible, confirmed with grep when completeness matters;
  Argus never answers wrong without a mark. The LDC's rulings: overloads
  under "resolved" must be said merged or split (a); test macros of TEST
  form, `useApi<T>()` explicit type arguments and `shared_from_this()`
  where the class writes `enable_shared_from_this<T>` are decidable from
  the text, so (b), not "will not do"; general macro expansion stays out.
  Reason: a session that trusts the marks knows when to grep; one that
  cannot must check everything, and then Argus saves nothing.

- 2026-12-30, Tom, direct: "Do not use argus itself to develop argus." In this
  repository code is read with plain tools (Read, grep, git); the built binary
  is run only as the thing under test (system tests, hand checks, the
  benchmark). It overrides the earlier "use Argus for every code query" here.

- The iteration cycle (2026-12-30, Tom, confirmed directly): each group is
  reds, fixes, the whole suite green, a patch version, commit, push, tag
  and install without asking again; then a report to the LDC (version,
  commit, count, cases fixed, who reported them, settings diff, and the
  benchmark, call-log and process figures once they exist), and straight on
  to the next group. A minor version (new features such as the root
  argument) goes to Tom first. Regressions in an installed tag go first.

- **The call log's shape (2026-12-30, mine, within the LDC's ask):**
  - One TSV file per local day under `~/.cache/argus/calls/`, capped at
    8 MiB, kept seven days. Plain appends and no lock, so a busy session
    never waits on the log.
  - Lines are keyed by `CLAUDE_CODE_SESSION_ID`, which the MCP server, the
    command line run by Bash and the status line's input all carry. That
    is surer than the parent-process match the `sessions/` records use.
  - The arguments are logged, cut at 200 bytes; the answer never is.
  - The status line counts from this log, so that CLI use in a worktree is
    seen (Dannan).
  - A session with calls of its own in the log counts as served, so a
    CLI-only worktree session shows its calls rather than "not serving".
  - Marks are worked out once, by `marks_of` beside the tools, for MCP and
    the command line alike, so the two never disagree in the figures.
  - The status line's work lives in `mcp::run_status_line` (testable on
    the fakes); only the watchdog thread and stdin are in the root.

- **Running servers upgrade themselves (2026-12-30, Tom's order through
  the LDC; design mine, ACCEPTED by the LDC with six conditions, listed
  under 0.1.6 in Resume here):** between requests, `argus mcp` notices its
  executable changed, self-checks the new one with `--version` under a
  deadline, and re-execs on the same stdio and pid with the initialize
  state carried in `--resume`. Reasons: every session gets a new tag
  without a restart; same pid keeps one server per session with no
  orphans; "differs" rather than "newer" lets a rollback propagate; a
  patch, as it adds no tool and no argument.

- **grep's `\|` falls back on an empty answer (2026-12-30, Tom, "Fallback
  on empty"):** a pattern is matched as written, `\|` a literal bar; when
  it matches nothing and holds `\|`, it is matched again with `\|` as
  alternation and the answer is marked ("no matches for a literal |; read
  \| as alternation: N matches"). Reason: one call answers GNU-style
  patterns, never silently empty, and literal-bar searches (`\|\|`, shell
  pipes, tables) keep their meaning.

- **A call on a type outside the index (2026-12-30, the LDC's ruling, for
  (c)):** such a call is reported as "outside the index: <type>", never as
  name-only, and a count keeps the two apart ("1 resolved, 2 outside").
  The reason: a name-only match suggests a caller that cannot be one.

- **The project is Argus (2026-12-30, Tom):** renamed from CodeScan, the
  folder included; the banner is "Argus - The Code Map".
- **One index format version (2026-12-30, Tom):** only the current
  version is read; manifest, segment and structure versions restart at 1
  under the new name. A change to what is indexed still raises them.
- **The repository is private on GitHub (2026-12-30, Tom):**
  `tomdionysus/argus`; `main` and `develop` are pushed there.
- **basemind is removed from the Mac (2026-12-30, Tom)**, worked with the
  LDC session; the no-grep hook is retired with it. Only untracked
  files were changed, each checked against its backup; hand-written rules
  and tracked files are left to each project's session.
- **0.1.0 is cut as the code stands (2026-12-30, Tom).** Not published as
  a GitHub release, no binaries: the tag and branches are in the private
  repository only.
- **Tom's answers on the plan (2026-12-30):** U1 before the install, as
  0.1.1, then install for every session here; an `argus setup claude`
  verb (Q4) that registers and allows in one step, with `--remove`; the
  improvement plan before delta reads, the watcher and `history` (Q3);
  `argus-bench` with the adoption gauge first (Q2). Q1 and Q5 stay open,
  their recommendations standing until he says otherwise.
- **`argus setup claude` edits the settings in place (2026-12-30, mine,
  within Tom's Q4):** registration goes through `claude mcp`, never by
  editing `~/.claude.json`; the allow rule is added to Claude Code's user
  settings with every other member kept in order and the old file kept as
  `settings.json.argus.bak`; settings it cannot parse are left alone and
  the rule is given to add by hand.
- **Registration with `alwaysLoad` (2026-12-30, mine, from the Claude Code
  docs):** tool search defers MCP tools by default, so the README
  registers with `add-json` and `"alwaysLoad": true`; the allow rule is
  `mcp__argus__*` (a bare `mcp__argus` is not the documented form).
- **An answer names its root and HEAD only when they differ (2026-12-30,
  Tom, "Only when it differs"):** the root and HEAD go on an answer only
  when the session's directory lies outside the root served or on another
  branch; nothing extra otherwise. Reason: a guard against wrong-tree
  answers without ten tokens on every call. It ships with the root
  argument (item 1).
- **Only tagged builds are installed (2026-12-30, Tom):** a develop build had
  been installed over `~/.local/bin/argus` without his word; he chose to cut
  0.1.2 and install that. Reason: every session runs the installed binary,
  so it must match a tag. Since then (Tom, 2026-12-30, "Yes you do") Argus
  has a standing yes to update `~/.local/bin/argus` and its setup; after
  each update the LDC gets the version, the commit and any `settings.json`
  diff, so it can tell the sessions.

- **The project tier is read when `map` answers, not stored (2026-12-30,
  mine):** the design's store had held "the LLMS.yaml as read"; reading
  the file from the working tree, as `show` reads source, is never stale,
  keeps source out of the store, and changes no format version. The
  answer's shape is the design's "map of a project".
- **The name's fallback to words takes a bare name only (2026-12-30,
  mine):** `Other::open`, `open*` or `net/x` that finds nothing answers
  empty, as before; words would drop the scope or the prefix the caller
  asked for, and `Find.NarrowsByScope` already required it.
- **Concept search's documents, in detail (2026-12-30, mine, within Tom's
  shape):** a module is no document, like a namespace; a definition's
  scopes come from its qualified name, not its parent, so a method defined
  out of its class is found by the class's name; a file's extension is
  not part of its name's terms (`cpp` would match every C++ file); a
  name's term counts once. Recorded in the design's "find, by words".

All Tom's, 2026-12-29 unless dated.

- (2026-12-30, mine) Where a file stands (own, test, vendored) is read from
  its path alone, by fixed names; no configuration key yet. Reason: the
  ranking only orders an answer and words its closing line, so a wrong
  guess costs little, and `map` of a vendored tree by its path still gives
  it in full. A `vendored:` key in the configuration is the follow-up if a
  project keeps such code under another name.
- (Mine, 2026-12-30.) `refs includes` resolves an include or import by
  path alone, as each language looks beside the file and from the
  directories of the tree, without a build's include paths, `tsconfig` paths
  or installed packages; its heading says "resolved by path". Reason: the
  index holds no build configuration, and a resolution that reads none is
  the same on every tree and never stale.
- (Mine, 2026-12-30.) The refs kinds are one `RefsKind`, not flags: they
  exclude one another.
- (2026-12-30.) MCP (step 5) comes before the LLMS.yaml tier. Reason: it
  reaches a trial in Tom's sessions soonest; the queries it serves exist.
- (2026-12-30.) The store records a structure version in its manifest,
  bumped with any change to a walk, and rebuilds cold on a mismatch. Reason:
  a file whose bytes are unchanged otherwise keeps the structure an older
  walk gave it, so an improved binary would answer from a stale index.
  Rejected: the binary's version (every release rebuilds every index, and
  builds between releases still go stale); bumping `segment_version` by hand
  (one forgotten bump serves stale answers silently).

- Argus is standalone. It links nothing from the Tir stack.
- One stdio MCP process for each session, sharing an on-disk index of
  mapped, immutable segments under an advisory lock. No daemon, no port.
- Structure is parsed with tree-sitter, vendored.
- The structured languages are C, C++, JavaScript, TypeScript, Rust,
  Python and shell (sh, bash, zsh and their kin).
- Every other source file is searched as full text. Binary files are left
  out.
- All four of basemind's faults are requirements: the daemon that drops,
  the weight in tokens, the stale index, the inaccurate results.
- The regular expression engine is written by hand: the trigram planner
  needs our own parser anyway, and RE2 would bring Abseil for the matcher.
- macOS and Linux for the first release.
- (2026-12-30) A file is binary when its first block holds a NUL byte, as
  git and rg decide it; text that is not UTF-8 is searched. Boost's Latin-1
  `.qbk` files were left out by the earlier rule.
- (2026-12-30) A walked tree skips `build`, `out`, `dist` and `target` only
  when they hold a build tool's marker (`CMakeCache.txt`, `build.ninja`,
  `.ninja_log`, `CACHEDIR.TAG`); unambiguous dependency directories are
  always skipped. Boost's `tools/build` is source.
- (2026-12-30) `gc` forgets a root on request (`gc <root>`) and plain `gc`
  also removes indexes unused for 30 days, by a `used` stamp in each store.
  The 30 days is mine: long enough to outlast a holiday, short enough that
  a tree indexed once (Boost's headers) does not stay for good.
- The banner reads "Argus - The Code Map"; the binary and the MCP server
  are `argus`.
- Reach over integration: Argus is a self-contained binary that serves
  MCP over stdio, which every agent host speaks, and the same verbs as a
  command line, which any agent with a shell can run. It is not shaped like
  basemind and has no Claude Code plugin; basemind is dropped once it is
  done (Tom: "integrating the same way it does is unnecessary"). P0 is
  `cmake --install` on the Mac and a `.deb` for the Debian nodes, with each
  host registered by one documented command. Release binaries, Homebrew or
  MacPorts, and the MCP registry come later, on Tom's word, since they
  publish.

Mine, within the plan (2026-12-29):

- (2026-12-30) A map's principal symbols are ranked by tier (types, then
  functions, then values) before uses, since uses are counted by name and
  a value's name (`text`, `at`) collides most; methods are known by their
  class, as an out-of-line definition's short name (`find`) collides too.

- The hosted CI set is Dannan's cut to the steps that apply before there is
  a package: check, release (x86-64, arm64), clang, tidy, asan, tsan,
  coverage, CodeQL, Dependabot. The package and `.deb` steps arrive with
  step 13; there is no ABI step, since Argus ships no library.
- Executables sit at the top of the build tree (`build/release/argus`,
  `build/release/argus_tests`); the subdirectories' binary folders are
  named apart from them (`lib`, `test`, `fuzz`).
- The watcher's real adapters (FSEvents, inotify) are step 6's; until then
  the port has only its fake.
- Binary files still get a file-table row (path, size, mtime, inode, kind
  `binary`), with no content indexed. Status can then say what was left
  out, and a restart can see from stat alone that nothing changed, without
  reading the file again. A file over the size bound (1 MiB) is kind
  `too_large`: its text is indexed but it is not parsed, as the design says;
  only its first 64 MiB are read.
- The store's methods avoid names the IoC check reads as the world
  (`Store::snapshot()`, not `open()`), rather than the check being loosened.
- The fuzz targets build only with `ARGUS_BUILD_FUZZING`, which
  instruments the whole tree; a plain test build never needs libFuzzer. On
  the Mac, `Segment.SurvivesResealedMutations` runs the target's body over
  5000 deterministic mutations, and a leading flag byte lets the fuzzer
  reseal the checksum so that it reaches the bounds checks.
- `argus status` folds the store's segments into one when there are more
  than 8, after it has printed its answer.
- The configuration (`~/.config/argus/config.yaml`) has `exclude`,
  `max_files` and `roots: <path>: exclude`; an unknown key is an error, so
  a misspelt one is not silently ignored.
- Trigrams are ASCII-folded and never span a line break: one index serves
  case-sensitive and insensitive search, grep matches within a line, and the
  matcher confirms every candidate. Postings are plain u32 file indices for
  now; compressing them (delta and varint) is for step 13's benchmark to
  justify, as is publishing a very large cold build in several segments to
  bound the indexer's memory (measured 2026-12-30: Boost's headers cold
  peak at 1.9 GB).
- A segment must hold all four sections (strings, files, trigrams,
  postings); unknown ones are still skipped. Posting runs are checked when
  read (a bad entry ends its run), not when the segment is parsed, so
  opening a store does not walk the whole index.
- The trigram index and the regular expressions live in `argus/text/`,
  namespace `argus::text`, as the design lays out.
- Patterns match runes: UTF-8 decoded, and a byte that is not valid UTF-8 is
  the rune 0x110000 + byte, so a pattern, regular or literal, can find any
  line a file holds. Case folding is ASCII, like the index. Lazy repetition
  is accepted and matches the same lines; doubled or possessive repetition,
  back-references and look-around are refused with a reason. Bounds: 4096
  bytes of pattern, nesting 100, counts 1000.
- The planner follows Cox (exact sets, prefixes and suffixes, joins), with
  exact sets of at most 16 strings of 64 bytes and affix sets of 64; a
  class of more than 64 runes plans as "anything". A part that needs a line
  break plans as "none".
- The matcher answers only whether a line matches; `grep` shows whole lines
  (cut at 240 bytes on a rune boundary), so match positions are not needed
  yet. Trailing `\r` is dropped before matching and showing.
- `grep`'s answer: "N matches in M files", then each file's path (relative
  to the root) and its lines as `N: text`, context as `N- text`, runs parted
  by `--`, the grep and rg convention agents already read. The budget counts
  omitted matches, not lines (`Answer::line` takes a weight). Finding
  nothing exits 0 ("a query that finds nothing succeeds"); errors exit 2.
  With no path it covers the directory it runs in, as `rg` does. Files are
  read when the query runs, so a match is never stale.
- The matcher's prefilter strings are taken from the pattern by the matcher
  itself, not from the trigram plan: the plan answers which files, the
  prefilter which lines, and a line's check must cost less than the machine.
- What is shown of a file is UTF-8 whatever the file holds: a byte outside a
  valid sequence is shown as `\xNN` (`core::clip`), so a Latin-1 line reads
  and MCP's JSON (step 5) can carry it.
- Until the first release no index exists outside this Mac, so a change to
  what is indexed needs no version; after it, such a change bumps
  `segment_version`, since an unchanged file is never read again.
- Definitions are found by a walk of the syntax tree, a table per language,
  not by tree-sitter queries: C and C++ declarators nest (pointers,
  references, qualified names, templates), which a walk unwraps in a few
  lines and a query cannot say in one pattern, and the walk gives nesting and
  qualified names on the way down. Upstream's `tags.scm` miss namespaces,
  methods in class bodies, macros and globals.
- A segment's whole-body checksum stays (Law 4), checked once for each
  segment a process opens; the cost is in opening it again, not in the hash
  (5 GB/s measured).

- (2026-12-30, mine) A parse error at file scope can fold the definitions
  after it into tree-sitter's error node. The walk reads what ends before
  the next line starting in column 0 and parses again from there to the
  error's end (included ranges keep the file's line numbers); all the
  passes together read no more than the file again, which bounded the worst
  Boost file from 9 s to 0.3 s.
- (2026-12-30, mine) A signature is the definition's text up to its body,
  or up to a constructor's member initialisers.
- (2026-12-30, mine) The symbols are checked when a segment is parsed (a
  linear pass, about 550 thousand records for Boost), so that their
  reader has no failure cases; the postings stay checked when read. The
  writer drops what the reader would refuse (a symbol without a name or
  with a span out of order), giving its children its parent.
- (2026-12-30, mine, amended the same day) `segment_version` is raised
  whenever what is indexed changes, before the first release as after it;
  it is 2 since the indexer began to parse. Keeping 1 left a store built
  between the symbol section and the parse with every unchanged file's
  symbols empty, and stat never sends such a file to be reread.
- (2026-12-30, mine) The executor gained `run_each`, a batch that waits
  for its own tasks, rather than the indexer waiting on posted tasks
  itself: the wait and the lock stay in the adapter, and a worker's index
  lets the root give each worker its own parser without a factory. Its
  wait has no deadline of its own; it is as long as the bounded work it
  is given (a file read capped in size, a parse bounded by the parser's
  nesting and recovery budgets).
- (2026-12-30, mine) `map` over its budget keeps the outer levels of
  nesting that fit rather than cutting the list in order, so a cut
  outline still shows the file's shape.
- (2026-12-30, mine) `find` answers from the best tier that has anything
  (whole name, then prefix, then close match) rather than mixing them, so
  an exact name is not buried under its prefixes; the heading says which
  tier answered. Close matches are a linear scan of the symbol table,
  skipped when a file matched by name.
- (2026-12-30, mine) A Markdown heading's qualified name is its text alone,
  not its path of headings, so `find` and `show` take a heading as
  written; its signature is the heading in ATX form whatever its style. A
  CMake target's signature is its name and its kind keyword, not its
  source list, which `show` gives.
- (2026-12-30, mine) A definition does not label its own first line in
  grep: that line already shows it, and the label of a declaration such as
  `int foo();` would only repeat it.
- (2026-12-30, mine) `show` of a name shows every whole-name definition,
  bodies before declarations, each with the comments just above it, and
  falls back to nothing (pointing at `find`) rather than guessing a close
  match: showing source is costly, so it shows only what was named.
- (2026-12-30, mine) A macro-named body (`TEST(Suite, Name) { ... }`) is
  qualified by the whole call and named by its last argument, because
  `TEST` alone would make every test indistinguishable in labels and
  `find`.
- (2026-12-30, mine) `refs` matches a name exactly, case included, unlike
  `find`: every structured language Argus reads is case-sensitive, so
  a folded match would only add wrong hits. The reference table is kept in
  folded order all the same, so a prefix or folded lookup can come later
  without a new format.
- (2026-12-30, mine) `refs` judges each use against the definitions the
  target names, from what is written (receiver's declared type, qualifier,
  enclosing definition, include and import reach), with no compiler: a use
  is resolved, matched by name only, or left out and counted. Reason: the
  design asks for it, and the index holds no build configuration. The
  rules are in `COMPLETED.md`. Within it:
  - A use on a base of the target's type is listed apart, `through a
    base:` (`Sure::related`): it reaches an override only where the call is
    dispatched, which the text does not say, so it is neither claimed nor
    hidden. `callees` names the declared type's definition. A member
    inherited and not declared again resolves to the base's definition; one
    declared again in the type, or in a base nearer than the target's, is
    left out.
  - A global `::name` is qualified through `::` (structure version 3): it
    is the definition in no scope and never a member. Reason: an adapter's
    method named for the system call it wraps (`SystemFiles::read` calling
    `::read`) counted as calling itself.
  - A typedef without `=` is by name, not followed: its signature does not
    say what it names without parsing a declarator.
  - A target naming more than 32 definitions is not judged (locals left
    out, the rest by name). Reason: the cost of judging is a use times a
    definition, and a name that common has no one definition to resolve to.
  - `callees` gives one row for each name and definition resolved to, so a
    name called on two types is two rows.
- (2026-12-30, mine) Qualified names join with `.` in JavaScript,
  TypeScript and Python and `::` in C, C++ and Rust, as each language
  writes them. A signature keeps `export`, `declare` and decorators, which
  say what a definition is; a Rust span starts at its attributes and a
  Python one at its decorators, with the doc comment above. A Rust `impl`
  is named by its type, so its methods qualify as `Type::method`. Every
  command a shell script runs is a call.
- (2026-12-30, mine) The occurrence table leaves out definitions' own
  names, which the symbol table already holds, and the stored form keeps no
  enclosing symbol: the line finds it again from the file's symbols, and a
  fixed record for each of Boost's 7.6 million occurrences would be about
  100 MB against 146 MB of source.
- (2026-12-30, mine) `refs callees` finds what a definition calls from the
  call occurrences inside its span, not from stored edges: the occurrences
  already hold every call with its line, and a second copy as edges would
  only grow the store. Relations (section 9) store only what occurrences
  cannot say: includes, imports, bases and implemented interfaces, as
  fixed records checked at parse, since they are few (tens per file).
- (2026-12-30, mine) The walks ignore an identifier of no bytes: tree-sitter
  supposes one (MISSING) in error recovery, and nothing was written there
  (found by `fuzz_structure` on `<<`).

- (2026-12-30, Tom) Law 2 exempts the MCP session's wait for its client:
  it is the session, not a work item; every wait inside a call keeps its
  deadline. An idle timeout would take the tools from a quiet session.
- (2026-12-30, Tom) basemind leaves his CLI for one launch only:
  `claude --continue --settings '{"enabledPlugins":{"basemind@basemind":false}}'`;
  nothing on disk changes. Superseded the same day: basemind is removed.
- (2026-12-30, Tom) A argus status line, in this project only
  (`.claude/settings.local.json` here) while Argus is on trial: whether
  the tree has an index, and the calls of this session and of today on this
  tree. The session is matched by the claude process that is parent to both
  the MCP server and the status line command, since Claude Code tells
  neither the session's id. The trial copy is uninstalled (Tom, 2026-12-30);
  `argus statusline` stays, and the README shows how to turn it on.
  Superseded the same day: see the next entry.
- (2026-12-30, Tom) The status line is on for every project, set by
  `argus setup claude` rather than by hand. Reason: after the install Tom
  expected it and saw none. The server also refreshes its index as it
  starts, and setup writes a `/argus` slash command that takes every CLI
  verb (Tom chose both, and every verb, over either alone). Reason: a new
  session's status line said "no index yet" until a call was made.
- (2026-12-30, Tom) After the trial, `refs` precision and the ranking of
  cut answers come before the LLMS.yaml tier. Reason: `refs` gave wrong
  callers for any common name, and "who calls this" is the question grep
  cannot answer; until it is right an agent still checks by grep.
- (2026-12-30, Tom) A seventh tool, `brief` (the name is mine), answers
  "what do I need to know to change this" in one call: the definition, its
  callers, its implementations and the tests that use it. Tom chose a new
  tool over a `with` argument on `show`. It amends the design's "Six
  tools".
- (2026-12-30, mine, on Tom's "commands ... to create an index, and use
  it manually") `argus index` is a verb: it builds the index of the
  project it runs in, or brings it up to date, and says what it holds. It
  is `status` by the name one reaches for; `status` stays. Reason: every
  verb already refreshes, so nothing was missing but the word, and a
  second code path would only drift.
- (2026-12-30, Tom) A stable copy of the binary is installed at
  `~/.claude/bin/argus` and this project's MCP registration and status
  line name it, not the build tree's. Reason: development rebuilds the
  build tree's binary under a running session, and `! argus ...` needs
  it on the `PATH`. Superseded: the trial copy is removed and the README
  installs with `cmake --install` (to `~/.local` there).
- (2026-12-30, Tom) Slash commands as well as the `!` prefix:
  `/argus-index` and `/argus <verb>`, in `~/.claude/commands`. Removed
  with the trial copy (Tom, 2026-12-30); `! argus <verb>` remains.
- (2026-12-30, Tom) Concept search (step 12) comes straight after `refs`
  and `brief`, ahead of the LLMS.yaml tier, history and delta reads.
  Reason: it covers the case no present tool does, not knowing the name to
  search for.

- (2026-12-30, mine) `brief`'s shape, within Tom's "a new tool": the
  calls in tests are a section of their own, apart from the callers, so
  that neither crowds out the other; rows are a file a line with the
  enclosing definitions and line numbers and no source text, since `refs`
  and `show` give the text; the calls through a base and by name are
  counted and not listed, since `refs` lists them; `callers: none` and
  `tests: none` are said, because they are what a change turns on; a name
  with several definitions is listed and not briefed, a type and its
  constructors excepted, since briefing several costs the budget of each;
  `overrides` is added to the sketch's `overridden in`.

- (2026-12-30, mine) Concept search's shape, within Tom's "after refs":
  it is `find` with words (`about`), not an eighth tool, and a name that
  finds nothing falls through to it, since the agent that guesses a name
  wrong would otherwise pay a second call. Documents are definitions,
  not files, so a hit is a place to read and not a file to search again.
  Terms come from the bytes and not the parser, so that every text file
  has them and strings and comments count. A light stemmer by hand, no
  dictionary. Tests rank after the project's own code, as everywhere
  else, because test names are sentences. Weak hits (under 3/10 of the
  best) are counted and not listed: the answer's size is the product.
  The weights (8, 3, 2, 1) and the floor are first values, to be judged
  on real trees when it runs.

- 2026-12-31, (b): a receiver chain is followed only in C and C++, the
  languages whose declarations the index types; elsewhere the walk records
  what it did before. A chain that cannot be followed falls back to its
  last step's old rule, so no answer gets worse. `[]` on a map is not
  followed (its element is not its first argument). In a body, `T x(a, b)`
  with bare names as arguments is read as a variable, not as the function
  declaration the grammar reads: block-scope function declarations are
  rare, and Forest Quest's fixture is one of many such variables. Reason:
  the benchmark's (b) cases, with 0 wrong as the bar.

## Waiting on Tom

- Q1 and Q5 of the improvement plan.
- Removing `~/.cache/codescan/` (the old index) and basemind's
  `~/.cache/basemind`, `~/.local/share/basemind`: outside the boundary.

## Work

Each step ends with its tests passing and is usable from the command line.
The order is Tom's of 2026-12-30; the numbers are the design's.

1. Skeleton: done (`COMPLETED.md`).
2. File set and store: done (`COMPLETED.md`).
3. Full-text search: done (`COMPLETED.md`).
4. Structure, first languages: done (`COMPLETED.md`).
7. The other languages: done with step 4 (`COMPLETED.md`).
5. MCP and the status line: done (`COMPLETED.md`); Argus's own
   `LLMS.yaml` comes with step 9.
8. **References.** `refs` that can be trusted, the ranking and `brief`:
   done (`COMPLETED.md`); I4 and overrides follow.
12. **Concept search.** Done (`COMPLETED.md`); I5 tunes it.
9. **Project tier.** The LLMS.yaml top of `map`: green on macOS, its
   Linux run owed; links into other projects need design text.
6. **Freshness.** The watcher, catching up before an answer, the stat
   fallback, two sessions racing.
10. **History.** `history` over git.
11. **Delta reads.** The session's memory of shown spans.
13. **Measurement and release.** 0.1.0 is cut (2026-12-30, Tom: "as the
    code stands"), installed by the README's steps. Still owed: `argus-bench`
    (I1), `docs/measurements.md`, the `.deb`, the release gate on Linux.

After the first release: the libclang precise mode for C and C++.

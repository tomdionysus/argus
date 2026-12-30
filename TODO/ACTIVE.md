# Argus: the plan

## Resume here

The design is in `TODO/2026-12-29-design.md`. Tom asked for autonomous
development towards an installable release (2026-12-29); questions go to him
interactively.

The state (2026-12-30, 17:00Z):
- Renamed from CodeScan to Argus; the index format is flat, every version 1.
  Backup before the rename:
  `~/.claude/backups/codescan-pre-argus-rename-2026-12-30.tgz`.
- basemind is gone from the Mac (record in `COMPLETED.md`; backups in
  `~/.claude/backups/basemind-removal-2026-12-30/`). Each project drops its
  own leftovers in a "Drop basemind" commit. `~/.cache/codescan` is Tom's.
- 0.1.2 is cut (Tom, 2026-12-30, "Cut 0.1.2, install it"): tag `0.1.2` on
  `main`, the status line, `/argus` and indexing at start, 343 tests. It is
  installed at `~/.local/bin/argus`, registered at user scope with
  `alwaysLoad`, `mcp__argus__*` allowed, the status line and
  `~/.claude/skills/argus/SKILL.md` written by `argus setup claude`.
- Tom ordered every agent to use Argus for all code queries (16:39Z,
  through the LDC). Sessions started before their registration have no
  Argus server at all: the status line says "not serving this session"
  and they must restart. The LDC tells them, and collects their faults.

0.1.3 (cut 30 Dec on Tom's word; moved to COMPLETED once installed and checked):
- Done, 344 of 344: a store whose older segments hold a removed file folds
  at the next fold whatever its count (`Snapshot::holds_removed`,
  `Store::compact`; red `Indexer.ARemovedFileLeavesTheCacheAtTheNextFold`;
  `Store.CompactionFoldsSegmentsAndRemovesOrphans` now replaces where it
  removed). tomcully.com's CV/ text is still in its store's segment 1
  (615 CV-only words, 81 whole lines, checked without printing); the next
  fold under 0.1.3 erases it: then recheck and tell the LDC.
- Done, 346 of 346: find's stricter fallback. A bare name that finds
  nothing takes only definitions in code (no file, part or heading) that
  hold every word, under "no definition named X; the nearest by words, not
  by the name: " (`FindWords.AFallbackNeedsEveryWordOfTheName`,
  `AFallbackTakesNoHeading`). Macha's `NoSuchThingAnywhere`, tomcully.com's
  and Forest Quest's misses now answer "no definition named".
- Done: an unknown CLI word says it is not a command; a word with a space
  says it came as one word (zsh's unsplit `$c`); only `history` is "not
  available yet". Checked by running the binary (the root has no unit test).
- Done, 346 of 346: the status line reads `workspace.project_dir` before
  `current_dir` and `cwd`, so a `cd` into a worktree no longer shows "no
  index yet" (Dagda; design text added; `StatusLine.ReadsWhatClaudeCodeGives`).
- Not faults: CLI exits (6, 20). Every refusal and usage error exits 2, an
  empty find 0, run without a pipe; the reports read a pipe's status.
- Tom: "Cut 0.1.3, install"; root and HEAD only when they differ, with item 1.
- Then cut 0.1.3, install (standing yes), tell the LDC the version, commit
  and settings diff (none).
- Solved, not an Argus fault: "MCP tools do not load after a restart" was
  Forest Quest, a background session (`claude daemon`, its process 47847
  since 25 Dec 19:33). Tom's restart was `claude attach 67707e39`, which
  reattaches to the same process and never rereads MCP config. A fresh
  `claude -p` in that tree lists all six tools. Remedy: end that
  background session and resume it in a new process, or `/mcp` reconnect.
- Usefulness reports in (30 Dec, 17:00-17:30Z: Macha, Tenkai, tomcully.com,
  Forest Quest, Dannan, Dagda, AthenaSIP, Nightcap, Tir ML, Ilmarinen; LDC
  numbering to 31). Themes, by cost: (a) BLOCKING for Dannan, Dagda, Lugh:
  `class DANNAN_API X` / `struct DAGDA_EXPORT X` not a type, members lost;
  `T _m DANNAN_GUARDED_BY(m)` indexed as a definition named the macro, and
  REQUIRES/EXCLUDES counted as calls. (b) call resolution: shared_ptr,
  unique_ptr, auto/self, returned references, member chains, typed TS
  fields, params and `new` locals, inferred returns; field writes; sibling
  members to out-of-line definitions; locals never bind to globals.
  (c) name-only matches: same language only, never prod into tests, only
  callables for a call, drop receivers resolved to other types, a qualifier
  naming no indexed namespace means "outside the index"; fold std callees
  to one line. (d) find miss noise (in hand), markdown ranked over code,
  case-folded matches unsaid. (e) roots: per-query root and worktrees (item
  1), extra read-only roots for dependencies, named ignored paths.
  (f) smaller: test macros (TEST, MACHA_FAST_TEST) as definitions; refs
  Agreement::stop where show resolves it; brief's path ignored in TS (12);
  includes matching system <time.h> by basename; Lua not indexed, YAML in
  the lang list with no outline; map budget fill and public-first symbols;
  show of markdown sections; show past-end MCP refuses, CLI clamps; CLI
  errors exit 0 (20); counts uses vs lines (21, 27); one-line function
  labels. Full texts are in this session's transcript of 30 Dec.

Next, in order:
0. The sessions' fault reports through the LDC (2026-12-30), each a red
   first. Checked and not Argus's: 1 (the CLI answering "not available
   yet": Tenkai's loop ran `$A $c` in zsh, which passes "map lib/Asset.ts"
   as one word; the message should still quote the whole word and say it is
   no verb) and 6 (a refusal exits 2 here; the 0 was a pipe's). Accepted:
   - 2. `struct DAGDA_EXPORT X` (an export macro) is not seen as a type, so
     map, find and refs miss most of Dagda, Dannan and Lugh.
   - 4, 8, 9. Calls left "by name only" or uncounted: on a reference a
     function returns (`gate_of(x).close()`), through `shared_ptr`,
     `unique_ptr` and `auto` receivers, `self->m()` in a lambda; a function
     passed as a value is no caller, so brief says "callers: none" while
     refs lists uses: brief must count those uses apart.
   - find's word fallback (Macha, Nightcap, Dannan, Tenkai, Forest Quest):
     Tom (2026-12-30): keep it, but only definitions holding every word of
     the name, under an unmistakable "not found" first line.
   - 5. brief's hint for a name of many definitions names `path`; and
     `path:name` is taken.
   - 11. Untracked files that are not ignored are indexed, as designed; the
     refresh line must say "tracked and untracked, not ignored", and a file
     that leaves the set must leave the store's cache files too.
   - 10. `readOnlyHint: true` on every tool; `statusline` with no JSON
     says it reads Claude Code's status JSON on stdin; `.yaml.example`
     and kin classified by the inner suffix; brief of a path points to map.
1. Gap reports from the sessions, through the LDC. The first, from Macha:
   trees that are not git roots (frozen copies under a git-ignored
   `build/scratch/`) cannot be indexed, so a query cannot reach them. Wanted:
   a way to name such a root, keeping the refusal outside it; and a check
   that a worktree with a `.git` file is its own root (`find_root` says
   yes). Tom's answer (2026-12-30): both, the explicit root argument on
   every tool and verb first, then a configured list of extra trees.
   Design text next, then tests, then code.
2. The improvement plan below: I1 with the adoption gauge, I8, I2 to I6,
   then I7. Q1 and Q5 are still Tom's.
3. Item 5's Linux run with `fuzz_project` (none since the rename); links
   between projects need design text first.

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

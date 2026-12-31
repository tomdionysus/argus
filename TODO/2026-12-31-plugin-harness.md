# Argus as a harness for knowledge plugins: design and refactor plan

2026-12-31. Status: the plan, with Tom's rulings of the same day folded
in. Nothing here is built. The round of questions to the sessions has
been sent, at Tom's word; no other step has started. It replaces the direction of `2026-12-29-design.md` where the
two differ; that document stays as the record of what the code does today
until each part is moved.

## The change, in Tom's words

- "Argus becomes a generic interface, keeping all the mechanism for
  exposing through cli and mcp that it already has."
- "Each index engine becomes a separate plugin (so lib or dll) that may or
  may not be enabled per project. All index engines and code knowledge
  systems are plugins - argus itself is just a harness for running them
  and allowing an agent to work with them."
- "Its output becomes probabilistic - given a generic query, each plugin
  supplies a set of results, comprising of the plugin identifier, the
  result itself, the context of the result (verbs, modes, etc depending on
  plugin) and a probability of accuracy. The plugin may also supply
  references, links or other data."
- "The intent is to allow the agent to make decisions about the code
  knowledge result intelligently, not to pretend that we can put a complex
  graph entirely behind a black box interface. We're moving beyond code
  search."
- "The plugin interface will be well specified and versioned, so that 3rd
  party plugins for different languages, concepts, views, etc can be
  easily created."

## Rulings (Tom, 2026-12-31)

1. **The boundary is a C ABI, static or dynamic.** A versioned C interface
   (a table of functions, with version negotiation) and a C++ wrapper
   header.
2. **A probability is measured per evidence class.** Each result names its
   claim and its evidence class. The number is the share of that class the
   benchmark found right, or a declared prior marked as not measured.
3. **A common query format, not a closed list of queries.** "Not all
   queries need to be generic, I just used the term to illustrate that
   there needs to be a common query format, freeform enough to handle not
   just languages but concepts. Plugins may do a lot more than handle a
   particular coding language." The reading he confirmed ("yes, sounds
   good"): one envelope every plugin receives, an open set of verbs, and a
   few verbs whose meaning the specification fixes so that two plugins
   answering the same question can be compared.
4. **Freeze now, refactor.** Only the fix for Tenkai's wrong answer is
   released from the old line, as 0.1.11. The uncommitted work is parked
   on a branch. The refactor starts from `develop` as it stands.
5. **Harness plus libraries.** The `argus` binary holds no engine. Every
   plugin, ours included, is a separate library installed beside it, and
   an installation is a directory. This replaces "one standalone binary".
6. **Factories.** "The rule is intended to prevent IoC academic silliness
   with 16 factories to use a simple 6 line function of 50 line class.
   Loading a plugin through a factory is acceptable." So a plugin's entry
   function may create the plugin; inside the harness and inside each of
   our plugins the rule stands as before.
7. **A fresh suite per plugin.** Each plugin gets a new suite written from
   the specification. Old tests are retired as their engine moves, and
   each list of retirements goes to Tom for sign-off. This replaces "a
   test is never deleted" for the engines; it stands for the harness code
   that is carried over.
8. **The sessions shape the specification.** They are asked what they
   need from probabilistic results before the specification is written,
   not told afterwards. Relayed by the LDC as Tom's: this session is in
   charge of that design and of how the round is run, and "It should use
   all available agents. The largest possible breadth of use case." The
   questions are at the end of this document.
9. **The first harness release is 0.2.0.** "We'll discuss further versions
   later. Fold in the relevant 0.2.0 work to this plan." So 0.2.0 is not
   dropped: it changes meaning. What `develop` already holds ships in it,
   and what was planned for it goes to the plugin that will own it (see
   "The 0.2.0 work, by owner").
10. **A repository may turn plugins off, and no more.** A file in a
    repository may disable installed plugins or pass them settings for
    that project. It can never cause one to load, nor name a library path.
11. **A new plugin early, as the proof.** One small plugin that never
    lived in the old code (JSON) is written alongside full-text, to test
    the interface on something that was not shaped by today's engine.
12. **Plan only, for now.** This plan is updated and committed. No fix, no
    release and no phase until Tom says. The one step he has started: the
    questions to the sessions ("Check it's 19. Send to ALL.").
13. **No lump: rebuild beside it.** The old code stays untouched in the
    tree. The harness and the plugins are built as new code next to it,
    and the old code is deleted in one step when the plugins cover it.
14. **Release what is built, now.** "Yes, release as 0.1.11": develop's
    tested state (the root named in the call, and the rest of the 464)
    with Tenkai's wrong-answer fix, from the old line. This amends
    ruling 4 for this one release and starts phase 0.
15. **History is the proof plugin**, in place of JSON (amends 11).
16. **Bands only, and calibration stays.** "They will do what they're
    told, to help with calibration. Bands only though." Answers show the
    evidence class and the band, never a number. The sessions are told
    to send verdicts, and those feed the calibration that sets each
    class's band.
17. **A git ref is a scope in 0.2.0**, beside a root.

## Reworked from the sessions' answers (2026-12-31)

Tom, on reading the answers: "lets rework the plan to give them what they
actually need". 19 of 22 sessions answered
(`2026-12-31-session-answers.md`). This section governs wherever a
section below disagrees with it; the phases are rewritten to match. What
is marked "proposed" waits on Tom.

### What they need, by how many asked

1. **The tree the work is in.** Ten said unasked that the server answers
   from the main checkout while the work is in worktrees, other branches
   and tags. A root named in the call is built already; a git ref is not.
2. **No silent gap.** The faults ranked highest are a missed caller, a
   file skipped without a word, a stale or wrong checkout, a count that
   contradicts its listing. Three said a miss costs more than a false
   hit. A probability mends none of these.
3. **Knowledge the language engines do not hold.** Markdown (which plan,
   decision or doc section names this) 17; history (the commit and why,
   a definition at a ref, what changed between two refs) 16; CMake
   (which target compiles this, with what) 15; YAML 15; which tests
   reach this, through fixtures and any depth 14; shell 14; JSON 7;
   routes 5; convention checks 5; config keys 4.
4. **Fewer checking calls.** All 19 check every uncertain line and will
   go on doing so; 13 of 16 act the same on 0.11 and 0.35. The one line
   that matters is "may I use this unchecked".
5. **Fewer tokens.** Whole groups cut, one line where two plugins agree,
   one `ask` tool, no sample sizes: all or nearly all.

### Is the plugin design still worth it

Yes, and more plainly than before. Item 3 is a list of separate sources
of knowledge, most of them not languages, several particular to one
project (routes, config keys, a convention check, gateware pins). A
harness that takes such a source as a plugin is the cheap way to add
them, and the only way a session or a third party adds its own. The
probability is worth less than the plan gave it: it stays as a label and
is no longer the centre of the work.

### What changes in the design

- **Bands only.** Every result carries its evidence class and a band:
  `certain` (use unchecked: exact by construction, or measured at 0.9 or
  above), `likely`, `possible`. No number and no sample size appears in
  an answer; an unmeasured class says `prior`. The measured table lives
  with each plugin and in the docs.
- **Calibration by instruction.** The band of a class is set from its
  measured share right: the benchmark's cases, and the sessions'
  verdicts, which the agents' agreement tells them to send whenever
  they check a result (`argus verdict <answer> right | wrong`, one
  call, no session state). The harness records verdicts by plugin and
  class; a class whose share moves across a band's edge changes band at
  the next release, and a wrong `certain` is a fault at once.
- **A class may be split by its plugin.** "Name only" ran from 1 in 20
  right to 10 in 10, by language, by how many definitions share the
  name, by arity. `cfamily` and `script` split it on those and each part
  is measured.
- **Every answer says how complete it is.** One line when anything is
  short: files or languages skipped, a plugin that failed or is off, a
  group cut for the budget, a class that cannot see some uses (macros,
  initialiser lists), a path that does not exist. Counts agree with
  listings. The conformance test holds each plugin to this, and it is
  the first of the harness's own tests.
- **Listing.** Groups at `likely` and above are listed; the rest are
  counted, with the exact argument that lists them; `all` lists
  everything; when nothing is above the line the best group is listed
  anyway. The budget drops whole groups from the least likely up and
  says so. Results from two plugins at one place are one line naming
  both, each with its own class; nothing is combined.
- **Scope is a root or a git ref.** The harness's file service hands a
  plugin the files of a checkout or worktree on disk, or of a commit
  read from git's objects, and the plugin cannot tell which. So every
  plugin answers at a tag or branch without code of its own. The store
  must reuse what two trees share, or a ref costs a whole index: to be
  designed in phase 1. (Ruling 17.)
- **`about` is the centre.** One name or path, and every enabled plugin
  says what it knows of it: the definition, the tests that reach it, the
  target that compiles it, the sections that name it, the commit that
  last changed it. Plugins still never call each other: the harness may
  resolve a name to places through the plugins that answer `find`, then
  ask the rest with the place.
- **Six tools and `ask`.** Every other verb goes through one `ask` tool;
  `ask` with no verb lists them from the manifests.
- **A verb for test coverage**, `tests`, defined by the specification
  and answered by each language plugin from its call graph: the tests
  that reach a definition, with the names a runner takes.
- **Text by default**; `format: json` stays, for scripts.

### Order

What 0.2.0 must hold is unchanged: the old line goes when the plugins
cover it. Within that the order follows demand: scope and completeness
first, in the harness; `history` as the plugin written from the
specification alone (ruling 15); the existing
`markdown`, `cmake` and `shell` engines widened to the questions asked
of them as they move; `yaml`, `json` and the project-kind plugins after
0.2.0, one release each.

## What Argus is afterwards

Three parts, with one direction of dependence: plugins depend on the
interface, the harness depends on the interface, and neither depends on
the other's code.

- **The interface**: `include/argus/plugin.h` (C) and
  `docs/plugin-interface.md`, the specification. Versioned on its own,
  apart from the release number.
- **The harness**: the `argus` binary. It owns everything a plugin should
  not have to write again, and nothing that knows a language or a search.
- **The plugins**: each one a library, an engine or a view. Full-text
  search is the first. A plugin serves whatever it declares: one language,
  a family of them, a file format, or something that is not a language at
  all (git history, the project tier, a build graph, a team's
  conventions).

### What the harness owns

- The command line and MCP, the status line, the call log, setup, the
  upgrade, the roots and the `allow:` list: as they are today.
- The file set and the ignore rules.
- Freshness. "Never stale" stays a law of the harness: before a query is
  answered, every enabled plugin has been given the files that changed.
  A plugin cannot answer from an old view, because it is never asked
  before it is told.
- The store's container: the manifest, segments, atomic publish, the
  locks, compaction and gc. Each plugin owns the bytes of its own sections
  and their version; the harness owns which files are live.
- Routing a query to the plugins that declared its verb and are enabled
  for the root.
- Merging, ordering, the token budget and rendering.
- Labelling a result's place. A plugin may declare that it can name what
  encloses a line (today's "labelled sections" in grep). The harness asks
  it, so that one plugin's results carry another's labels without the two
  knowing each other.
- Loading plugins, checking their interface version, and reporting one
  that failed to load or overran its deadline.

### What the harness does not do

- It does not combine probabilities across plugins. Where two plugins
  report the same place, it shows them together and says so; the judgement
  is the agent's. A harness that multiplies numbers is the black box
  again.
- It does not interpret a plugin's own verbs or data.
- With no plugin installed it answers nothing but its own verbs (status,
  setup, version), and says which plugins it looked for and where.

### The query

One envelope, the same for every plugin:

- `verb`: a name. Either one the specification defines, or the plugin's
  own (`<plugin>.<verb>`).
- `subject`: a string. A name, a pattern, a path, a phrase, a question.
- `args`: named values (modes, kinds, flags), declared per verb by the
  plugin, so the harness can build MCP schemas and `--help` from them.
- `scope`: the root, path filters, and optionally which plugins to ask.
- `budget`: tokens.

Verbs the specification defines, as a starting set (today's tools, which
keep working by these names): `map`, `find`, `show`, `brief`, `refs`,
`grep`, and `about` (today's `find --about`). A plugin answers those it
can and ignores the rest. A plugin adds what it likes: `history.log`,
`cmake.targets`, `conventions.check`.

### The result

Each plugin returns a set of results and a summary. One result:

- `plugin`: its identifier.
- `claim`: what is being asserted, from an open vocabulary with a fixed
  core: "text matches", "defines", "calls", "references", "includes",
  "implements", "is about". A probability belongs to a claim; "line 40
  contains `open(`" and "line 40 calls `Session::open`" are different
  claims about the same line.
- `subject` of the claim, where it has one (the definition called).
- `where`: path and lines. Optional: a concept may have no place.
- `text`: the result itself.
- `evidence`: the class of evidence, declared in the plugin's manifest.
- `p` and its `basis`: measured (with the sample size) or prior.
- `context`: the verb and modes that produced it, and the plugin's own
  named values.
- `links`: other places, URLs, or follow-up queries worth asking.
- `data`: optional, the plugin's own.

The summary counts what was found per evidence class, including what was
ruled out and not listed, so that "nothing" and "nothing shown" stay
different answers.

### Evidence classes and calibration

Today's marks become the first classes. They already carry the meaning;
they lack only the number.

| Today's mark | Claim | Evidence class |
| --- | --- | --- |
| a grep line | text matches | exact, by construction |
| a definition found by name | defines | parsed |
| resolved | calls, references | receiver typed; through `this`; scoped name |
| resolved, overloads merged | calls one of N | overloads not told apart |
| through a base | calls | may reach an override |
| matched by name only | calls, references | name only |
| outside the index | not a use of it | receiver's type not indexed |
| left out | not a use of it | ruled out (counted, not listed) |
| `--about` hit | is about | ranked by words |
| close match on a miss | may be meant | spelling |

- The benchmark becomes the instrument. Each case records, per result,
  whether the claim was right. A run produces a calibration table per
  plugin: class, right, total. The table ships with the plugin's release.
- Until a class is measured it carries a prior, and says "prior". No
  numbers are invented in this plan; the first priors come from the 0.1.10
  benchmark and the sessions' answers in phase 1.
- A class that is exact by construction says so and is not measured.
- The benchmark's trees are ours. The specification says what a
  probability does and does not promise: the measured rate on named
  corpora, not a guarantee on the reader's tree.

### How it reads

The cost of this design is tokens: an identifier, a context and a number
on every result would undo "smaller than the grep it replaces". The
renderer groups by plugin, claim and evidence class and says each once.
The shape, with illustrative numbers only (the sessions' answers settle
numbers against bands, and what is listed by default):

```
refs net::Session::open  callers
cfamily  calls net::Session::open  (net/session.h:7)
  receiver typed   p 0.97 (n 412)   5
    net/dialer.cpp  connect 4, 5; retry 8
    io/copy.cpp     copy 7
  name only        p 0.11 (n 230)   1
    io/pipe.cpp     drain 9
  receiver's type not indexed       1   asio::io_context, not listed
  ruled out                         3   not listed
text  `open(` on a line  exact      14 lines, 5 not listed above
```

- The default answer is this text. `format: json` gives the same results
  as data, for an agent that wants to compute on them.
- "An answer is smaller than the grep and Read calls it replaces" stays a
  law, now of the renderer, and the benchmark keeps measuring it.

### Plugins: what one is

- **A manifest**: identifier, version, the interface version it was built
  for, the files it claims (extensions, names, shebangs), its verbs with
  their arguments, its evidence classes with their calibration, the
  settings it accepts, and the version of its stored data.
- **Indexing**, in two steps so that the harness keeps the parallelism and
  the one-publish rule it has today: `extract` (one file's bytes to that
  file's record; pure, called on the workers) and `build` (a segment's
  records to the plugin's section). A change to a plugin's data version
  rebuilds that plugin's sections only.
- **Answering**: `query`, given the envelope and a view of its own
  sections with the live files marked, emitting results through a
  callback, under a deadline it must honour.
- **Host services**, handed to it at open and the only way it reaches
  outside itself: read a file of the root, its stored sections, the log, a
  deadline to check, memory for results. No clock, socket, thread or
  environment of its own: the rule that holds for a class in Argus holds
  for a plugin of ours, and the specification asks it of others.

A plugin is not a language. C and C++ are one plugin serving two
languages, because a C header is used from C++ and one resolver must see
both; JavaScript and TypeScript likewise. "Matches only within one
language family", built this week as a rule, then holds by construction.

### First-party plugins

| Plugin | From today's code | Verbs |
| --- | --- | --- |
| `text` | `argus/text`, `query/grep` | `grep` |
| `json` | new, the early proof | `map find show` |
| `cfamily` | `lang/c_family`, the resolver's C and C++ rules | `map find show brief refs` |
| `script` | `lang/script`, the resolver's JS and TS rules | the same |
| `python`, `rust`, `shell` | `lang/python`, `rust`, `shell` | the same, as far as each goes |
| `words` | `text/terms`, `index/documents`, find's about | `about` |
| `markdown` | the heading outline | `map find show` |
| `project` | `lang/project` (LLMS.yaml) | `map` |
| `cmake` | the target rules in the resolver | `find refs` |
| later: `yaml`, `history` and others | new | theirs |

The language plugins share the walker and the general part of the
resolver as source, and each links its own copy of the tree-sitter runtime
and its grammar with hidden symbols. No plugin depends on another library
of ours at run time: one file is one plugin.

### Installing, loading and enabling

- **An installation is a directory.** `<prefix>/bin/argus` and
  `<prefix>/lib/argus/<release>/plugins/<id>.dylib` (`.so` on Linux). The
  plugin directory is keyed by release so that a server still running the
  old binary keeps the plugins it was built with while an upgrade puts the
  new ones beside them; `gc` removes a release's directory once no server
  of that release runs. The in-place upgrade and `cmake --install` are
  restated for this, and it is the part of "the mechanism it already has"
  that changes most.
- **Loading** goes through a new port for opening a library, with its
  adapter in `argus/system` and a fake for tests. The interface version is
  checked before anything else is called.
- **Loading is running code.** A library loads from two places only: the
  installation's own plugin directory, trusted as the binary is, and
  directories named in the user's own `~/.config/argus/config.yaml`, which
  Argus never writes. Nothing inside a repository, and nothing relative to
  the working directory, can make Argus load anything.
- **Enabling** is by root, in the user's file: which installed plugins
  serve which root, all of ours by default.
- **A repository's say** (ruling 10): a file at its root may turn
  installed plugins off for it and pass settings a plugin's manifest
  declares. An unknown plugin or setting there is ignored and reported by
  `argus status`, never an error and never a load. Tom's rule that no
  repository but this one mentions Argus stands for his own: his roots are
  set in the user's file, and the repository file exists for others.
- **In-process, so a plugin can crash the server.** The specification says
  so. What Argus can do: check versions, pass deadlines, report overruns,
  and stop asking a plugin that overran for the rest of the session.
- **Static linking** stays in the interface (ruling 1) and is how the
  tests reach a plugin's code. The shipped harness links none.

### Versions

- The interface has its own version, `major.minor`. A harness loads a
  plugin of the same major and an equal or older minor.
- While the interface is unproven it is version 0, and says it may break.
  It is frozen as version 1 only after two plugins of different kinds (one
  language, one not) have been written against it by reading the
  specification alone.
- The first harness release is 0.2.0, with the interface at version 0.
  Release numbers after that are not decided.

### Tests

- Each plugin has its own suite, written from the specification and the
  design text for that plugin, red first. It links the plugin's objects
  directly.
- The harness's suite runs against fake plugins, and keeps every test of
  the code it carries over (MCP, roots, config, file set, store container,
  upgrade, setup, system).
- A conformance test loads each built library through the C interface and
  holds it to the specification: the manifest, versions, deadlines, a
  query on a fixture. It is also what a third party runs.
- Assumed, to keep "one test binary; run it": `argus_tests` still holds
  all of the above for our own code.
- Retirement: as each plugin lands, a list is drawn up, one line for each
  old test of its engine: the new test that holds the same requirement,
  or why the requirement is gone. Tom signs the lists off before the one
  step that deletes the old line. The record keeps both counts: old tests
  (464 today, unchanged until the switch) and new tests added.
- `IocCheck` covers the harness and each of our plugins, with each
  plugin's entry file named as its root.

## The 0.2.0 work, by owner

Already on `develop` (464 tests; the record is `COMPLETED.md`), and
carried into the harness release as it stands or moved with its engine:

| Built | Goes to |
| --- | --- |
| the root argument, `allow:`, `trees:`, four other roots kept open | harness |
| bounded upgrade checks | harness, restated for a directory |
| paths that match no file are named; one-sided `-A`, `-B` | harness (paths), `text` |
| (b): initialiser constructor calls, `make_unique` locals, conditional locals, test macros with a string | `cfamily` |
| `(2 calls)`, overloads named once, brief's callers head | `cfamily`, `script`, and the renderer |
| (c) built: same language family, never production into tests, only what may be called, unindexed callees folded | by construction (family), the structure plugins (the rest) |

Planned for 0.2.0 and not built; the cases are in `ACTIVE.md`'s backlog:

| Planned | Goes to | As |
| --- | --- | --- |
| "outside the index: <type>" (parked on a branch) | `cfamily`, `script` | an evidence class |
| (c): receivers resolved to other types dropped; a qualifier naming no indexed namespace; argument counts; 59, 60, 63 | `cfamily`, `script` | evidence classes and what is listed by default |
| (b), second round: smart-pointer chains, `auto self`, returned references, range-for, `Reader in(bytes);`, `T t(x);` | `cfamily`, `script` | resolution |
| (d): ranking, 42, 45, 57, 58, "no strong match" | `words`; the harness's ordering | the "is about" class, with a floor |
| close matches labelled as guesses (39) | the structure plugins | the "may be meant" class |
| CMake target uses (64) | `cmake` | its own plugin |
| Markdown by heading, show a section by title | `markdown` | |
| YAML and Lua outlines | `yaml`; a `lua` plugin, later | |
| `history`, `--rev` | `history` | the first plugin that is not a language |
| `grep -l` (62), casts are not calls (66), minified JS (34) | `text`, `cfamily`, the file set | |
| ignored paths said to be outside the index (54) | harness | |
| I2, I3 (brief's members, show's shape) | the structure plugins | |
| I8 (server instructions, `alwaysLoad`, annotations) | harness | built from the manifests |
| I7: delta reads, the watcher | harness | after 0.2.0 |
| the 0.2.0 release tasks: a benchmark lookup on another root, the process watch, the config lines in the release notes, retest notes | phase 5 | |

## The refactor

Two changes are being made: who owns what (the split), and what an answer
is (the result model). By ruling 13 neither is made in place:

- **The old line stays whole.** `argus/` and `tools/argus.cpp` build the
  `argus` of today, with its 464 tests, until the last phase. Nothing in
  it is edited for the refactor; it changes only for a wrong answer
  released from `main`, and each such fix is listed to be carried into
  the plugin that will own it.
- **The new line is built beside it**: `include/argus/plugin.h`,
  `harness/`, `plugins/<id>/`, each with its own tests. It uses the old
  line's code that needs no change where it stands (`core`, the ports,
  the system adapters) and takes the rest by copy: a plugin's source
  starts as a copy of its engine and is then written to the interface.
  The new binary has a working name, `argus-next`, and is never installed
  under it.
- **Both answer the same benchmark.** Old and new run side by side on the
  same cases at every phase, which is a fairer gate than a count of
  restated tests.
- **One switch.** When the plugins cover what the old line answers, the
  old code and its tests are deleted in one step, the new binary takes
  the name `argus`, and that is 0.2.0.

Nothing reaches the sessions before 0.2.0 except wrong answers, which are
still released at once from `main`.

### Phase 0: freeze

1. Park the uncommitted "outside the index" change on
   `feature/outside-index`, marked as not yet built or run.
2. Fix Tenkai's wrong answer (`brief Scene path=[lib/Scene.ts]` crediting
   importers' uses to "other `Scene`s") on a branch from `main`, red test
   first. Release as 0.1.11 under the standing cycle, install, tell
   Tenkai, one line to the LDC. Merge back to `develop`.
3. A note to the sessions through the LDC: what 0.2.0 now is, and that
   the root argument and the rest already built reach them with it.
4. `CLAUDE.md`'s text put to Tom for the rules the rulings changed: what
   the repository is, the binary, the tests, the build and install lines.

Consequence to accept: Anghammarad's worktrees and Ilmarinen's root case
are answered by code that is built but not installed until 0.2.0.

### Phase 1: the sessions, then the specification on paper

1. The questions at the end of this document go to the sessions; their
   answers are tabulated in `TODO/2026-12-31-session-answers.md`, with
   every split shown, and put to Tom.
2. `docs/plugin-interface.md`, version 0: the envelope, the result, the
   manifest, indexing in two steps, host services, deadlines, thread
   safety, versions, installing and loading, and what a probability
   promises.
3. `include/argus/plugin.h` and the C++ wrapper, as headers only.
4. The evidence classes of every engine we have, from the table above,
   with priors and where each prior came from.
5. The new wording of "What the answers mean", drafted from the sessions'
   answers.
6. The benchmark's case format extended to judge results per claim.

Gate: Tom reviews the specification. No engine code moves before that.

### Phase 2: the harness, and two plugins as the proof

1. `harness/`: the result model with class, band and the completeness
   line; the router, including name-to-place; the renderer and its
   listing rule; the host services; against a fake plugin.
2. Scope: a root named in the call, then a git ref through the file
   service, with a git port, its adapter and fake.
3. The library port, its adapter and fake; the plugin directory; the
   interface version check.
4. The store's container (the harness's file table and liveness, a
   section per plugin, reuse between trees, compaction and gc over
   sections it does not understand), and the indexer calling each
   plugin's `extract` on the workers and its `build` at publish.
5. `text`: the first plugin, with its fresh suite. The first retirement
   list is drawn up (see phase 5).
6. `history` (ruling 15): new, from
   the specification alone, small at first: what last changed a file or
   a line range, and a file as it stood at a ref. Whatever was awkward
   in writing it is a finding against the specification.
7. `ask`, `verdict`, and the conformance test on both plugins.

Gate: the suite; `grep` no larger and no slower than 0.1.10 on the
benchmark; an index of the largest tree here in no more time than today;
Tom has seen `grep` in a worktree and at a tag, and a history answer, on
two trees.

### Phase 3: C and C++, where the model is tested hardest

1. The structure support source (walker, the general resolver), then
   `cfamily`, with its suite.
2. The resolver's `Sure` values and `Judged` counts become evidence
   classes, "name only" split as above; the parked "outside the index"
   work lands here; the (c) and (b) items of the table above.
3. `tests` for C and C++; `about` joining `cfamily`, `text` and
   `history` on one name.
4. The benchmark runs in its new form and gives the first measured
   table, a row for each class and each part of a split class.

Gate: the benchmark's right and wrong counts no worse than 0.1.10's, with
0 wrong; answers no larger in tokens on its cases; Tom has seen `refs`,
`brief` and `about` answers on two trees.

### Phase 4: the other engines

1. `script`, carrying 0.1.11's fix and 63, with `tests`; then `python`,
   `rust`.
2. `markdown`: besides what it holds now, which section names a symbol,
   a path, a `file:line` or a key.
3. `cmake`: which target compiles a file, with which options and
   defines, and which test target runs it. `project`.
4. `shell`: which script runs a binary or another script, with what
   arguments.
5. `words`, with (d).
6. `IocCheck` covers `harness/` and `plugins/`.

After each: its suite, the conformance test, the benchmark beside the old
line, and its retirement list drawn up: each old test of that engine
against the new test that holds the same requirement, or why the
requirement is gone.

### Phase 5: 0.2.0

1. The switch: Tom signs off the retirement lists; the old line and its
   tests are deleted in one step; `argus-next` becomes `argus`.
2. Installation as a directory; the upgrade restated; `cmake --install`.
3. Configuration: where plugins may load from, which are enabled for
   which root, and the repository's file. `argus status` lists plugins,
   versions, and what failed or was ignored.
4. The server instructions and tool list built from the manifests (I8).
5. Release, with the 0.2.0 tasks of the table above. The new "What the
   answers mean" goes to the sessions with it.

### Phase 6: after 0.2.0, a plugin a release, by demand

1. `yaml` and `json`: keys and where they sit, and "which code reads
   this key" as a string match said to be one.
2. `history` by definition: what changed between two refs, by
   definition added, changed or removed.
3. A template plugin and the conformance test as a third party would run
   it; then one project-kind plugin as the worked example (a convention
   check such as the IoC rule, or a route table), written in a
   session's own tree.
4. What phases 2 to 5 taught is folded into the specification, and the
   interface is frozen as version 1.

## Risks, and what answers each

- **The numbers mislead.** A measured rate on our trees is read as a
  promise. Answer: the sample size is shown, the basis is named, and the
  specification says what is promised.
- **Answers grow.** Answer: grouping, the token law, the benchmark as a
  gate in phases 2 and 3.
- **Fresh suites lose a requirement the old tests held.** Answer: the
  retirement lists, line by line, and the benchmark, which is independent
  of both suites.
- **Dividing the resolver breaks resolution.** Answer: the benchmark's
  bar of 0 wrong at phase 3, and the cases in the backlog as the new
  suite's source.
- **The interface is frozen too early.** Answer: version 0 until two
  plugins exist that were written from the specification alone; `json` in
  phase 2 is the first early warning.
- **A third-party plugin crashes or stalls a session.** Answer: stated in
  the specification; deadlines; loading only from the installation and
  the user's file. Separate processes were considered and not chosen.
- **An upgrade leaves a binary and plugins of two releases together.**
  Answer: the plugin directory keyed by release.
- **Two lines drift.** A fix to the old line is missing from the new.
  Answer: only wrong answers touch the old line, and each is listed for
  the plugin that must carry it.
- **Sessions wait.** No fixes reach them until 0.2.0 except wrong answers.

## Open

1. Tom: `argus_tests` stays one binary for the new line (assumed).
2. Tom: the name and form of the repository's file.
3. The four sessions still to answer the follow-up or the round:
   AthenaSIP Server, Lugh, Mimir, and Dannan (follow-up only).

## Questions for the sessions

For every open session, whether or not it has used Argus much: the
widest range of trees and uses is the point (Tom, through the LDC).
Answered by number, a line or two each; "no view" is an answer. What they
are told first: answers will come grouped by the plugin that produced
them, the claim made and the kind of evidence behind it, each group with
a probability that the claim is right (the example under "How it reads").

0. **Your tree.** Its languages and file kinds, its rough size, and how
   much you have used Argus so far (daily, a little, never, and why not).
   Feeds: reading every other answer, and the breadth of the plugin list.
1. **Numbers or bands.** Would you act differently on `p 0.11` and
   `p 0.35`, or do you only need bands (certain, likely, possible,
   unlikely)? Feeds: what the renderer prints. Answer: numbers, bands, or
   both.
2. **What you do with an uncertain line today.** When refs or brief gives
   "matched by name only" (or any search gives you a doubtful hit), do
   you check it (show, grep, Read), act on it, or skip it? Of those you
   checked lately, about how many were right? Feeds: the first priors,
   and whether a follow-up query on a result is worth its tokens. Answer:
   a choice, a rough count, one example.
3. **What is listed by default.** Should a low-probability group be
   listed, or counted with one line saying how to ask for it? Feeds: the
   default cut. Answer: list all; list above a threshold; count only.
4. **The budget.** When an answer must be cut, which goes first: the
   least likely groups whole, or lines from every group in proportion?
   Feeds: the cut rule. Answer: a choice.
5. **The basis.** Do you want the sample size (`n 412`) or "prior"
   (not measured) on every group, only on unmeasured ones, or never?
   Feeds: the renderer and the token cost. Answer: a choice.
6. **Two plugins, one place.** When full-text and a language plugin both
   report the same line, one line naming both, or each in its own group?
   The harness will not combine their numbers. Feeds: merging. Answer: a
   choice.
7. **What is a fault.** The agreement today: map, show, find by name and
   grep are exact; a resolved reference is trusted and a wrong one is a
   top-rank fault; nothing is wrong without a mark. With probabilities,
   what should you report: a wrong result in a class called exact; a class
   whose rate on your tree is far from its number; anything else? Feeds:
   the new agreement. Answer: your wording, or yes or no to each.
8. **Verdicts.** Would you tell Argus when a result proved right or
   wrong, so the numbers are measured on your tree? How much is
   acceptable: nothing; one line when you happen to check; only faults?
   Feeds: calibration. Answer: a choice.
9. **Text or data.** Would you ever ask for an answer as JSON to compute
   on, or always read the text? Feeds: whether `format: json` is worth
   building first. Answer: a choice, and for what.
10. **Beyond code search.** Name up to three questions about your project
    that no tool answers now and you answer by reading: history, the
    build, conventions, ownership, what a change touches, hardware,
    protocols, data. Each as the question and the answer you would want.
    Feeds: the open verbs and which plugins come first.
11. **Files that go unanswered.** Which kinds in your tree does Argus not
    help with (YAML, JSON, CMake, shell, Markdown, SQL, HDL, others)? One
    question you would ask of each. Feeds: plugin order.
12. **A plugin that failed.** If one plugin failed to load or ran out of
    time, should the call answer with the rest and say so in one line, or
    fail? Feeds: the harness's rule. Answer: a choice.
13. **How new verbs appear.** Each MCP tool costs tokens in every session.
    Should a plugin's own verbs each be a tool, or all go through one
    `ask` tool beside the six? Feeds: the tool list. Answer: a choice.

The round: sent on 2026-12-31 to all 22 open sessions, each by name, as
a pointer to `TODO/2026-12-31-session-questions.md` (the same text, with
what is changing and the example): Miach, Kvasir, AthenaSIP Server, the
LDC, Tir ML, Dagda, Tenkai, Corvus Radioberry, Ilmarinen, Dannan, Louhi,
tomcully.com, Nightcap, Lugh, Macha Phone Client, T.O.M.S, Forest Quest,
Aonbharr, Macha, Anghammarad, Mimir, Corvus LoRa. Answers come straight
to this session and are tabulated per question in
`TODO/2026-12-31-session-answers.md`, every split shown, then put to Tom.
The LDC says which sessions open later and nudges, on asking, those that
have not answered. Question 2 matters most from those who reported
name-only noise; 0, 10 and 11 from everyone.

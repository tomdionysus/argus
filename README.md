# Argus - The Code Map

Argus is a code search engine for coding agents. One binary, `argus`,
answers the questions an agent otherwise spends grep and Read calls on: what is
in this project, where is this defined, show me it, who uses it, where does this
text appear, what changed here. Every answer fits a token budget, names the
enclosing symbol of each hit, and is read from an index that is brought up to
date before the answer is given.

It serves its tools over MCP on stdio, which any agent host can register, and
the same verbs on the command line, which any agent with a shell can run.

Status: 0.1.10, for macOS and Linux. It serves `map`,
`find`, `show`, `brief`, `refs` and `grep`; `history` is not built yet.

## Install it and use it with Claude Code

1. Install the build tools and the two libraries (GoogleTest only for the
   tests):

   ```
   sudo port install cmake ninja yaml-cpp gtest                      # macOS, MacPorts
   brew install cmake ninja yaml-cpp googletest                      # macOS, Homebrew
   sudo apt install g++ cmake ninja-build libyaml-cpp-dev libgtest-dev  # Debian, Ubuntu
   ```

2. Build it and install the one binary into a directory on your `PATH`
   (here `~/.local/bin`):

   ```
   git clone https://github.com/tomdionysus/argus.git
   cd argus
   cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build build/release
   cmake --install build/release --prefix ~/.local
   argus --version
   ```

   With MacPorts add `-DCMAKE_PREFIX_PATH=/opt/local` to the first
   `cmake`.

3. Set it up with Claude Code once, for every project:

   ```
   argus setup claude
   ```

   This registers the binary just installed as the `argus` MCP server at
   user scope (through `claude mcp add-json`) with `alwaysLoad`, which keeps
   its tools loaded at the start of every session rather than behind tool
   search, and adds the rule `mcp__argus__*` to `permissions.allow` in
   `~/.claude/settings.json` (or under `$CLAUDE_CONFIG_DIR`), so its tools,
   which only read, run without a prompt. It also sets `statusLine` there
   to `<this binary> statusline` (see "Status line" below), unless another
   status line is already set, which it leaves alone and says so, and
   writes the slash command `/argus` as the user skill
   `~/.claude/skills/argus/SKILL.md` (see "By hand, in Claude Code"). The
   settings keep every other
   entry in its order; the file as it was is left beside it as
   `settings.json.argus.bak`. Running it again changes nothing that is
   already right.

4. Or by hand, the same steps (the slash command is optional):

   ```
   claude mcp add-json --scope user argus '{"type":"stdio","command":"/Users/you/.local/bin/argus","args":["mcp"],"alwaysLoad":true}'
   ```

   and in `~/.claude/settings.json`:

   ```
   {
     "permissions": { "allow": ["mcp__argus__*"] },
     "statusLine": { "type": "command", "command": "/Users/you/.local/bin/argus statusline", "refreshInterval": 10 }
   }
   ```

5. Start a new Claude Code session in any project. `/mcp` lists `argus`
   as connected. `claude mcp list` from a shell shows the same.

There is nothing else to run. The server Claude Code starts for a session
builds or refreshes its project's index straight away, in the background,
under a second for a few hundred files and about 20 s for 16,000; a call
made meanwhile waits for it, and every call brings the index up to date
before it answers. The index lives in
`~/.cache/argus/`, never in the repository. Claude then has six tools:

| Tool | Asks | Instead of |
|---|---|---|
| `map` | what is in this project, or in this directory or file | `ls`, `find`, reading files for their shape |
| `find` | where is this defined, by name, by kind or path, or by words (`about`) | `rg` for a name, guessing names |
| `show` | the source of one definition, or a line range | Read of a whole file |
| `brief` | everything needed to change one definition: its source, callers, implementations, tests | `show` plus several `refs` |
| `refs` | who calls this, what it calls, who implements it, who includes this file | `rg` for a name, then reading each hit |
| `grep` | where does this text appear, each hit with its enclosing definition | `rg` |

To ask for Argus by name, say so ("use argus to find who calls
Session::open"). A line in your own `~/.claude/CLAUDE.md` makes it the
habit:

```
Code lookups go through the argus MCP tools (map, find, show, brief, refs, grep) before rg, find or Read.
```

To run a verb yourself, start a line with `!` at Claude Code's prompt (see
"By hand, in Claude Code" below). To remove Argus: `argus setup claude --remove`
(or `claude mcp remove argus --scope user`, and the allow rule, the
status line and `~/.claude/skills/argus/` by hand),
delete the binary, and delete `~/.cache/argus/`.

## Upgrading

Pull, build and install again, as in step 2:

```
git pull
cmake --build build/release
cmake --install build/release --prefix ~/.local
```

The install writes a new file, not over the old one. A server already
running notices this within a second, between requests or after its next
answer, and checks the new binary: it
must run, print its version, and differ from the running version. The new
binary then brings the index up to date, at a lower priority than the
sessions (`argus index --background`). The servers check one at a time,
under a lock in the cache directory, and the first to ask the new binary
its version keeps the answer there for the rest. However many servers move at once,
a large build of one root is parsed once: the first holds the store's build
lock, and the others wait for it and find the work done ("0 indexed (809 by
another process meanwhile)"). At the next quiet moment (every answer
written, no request waiting, and the session's first refresh done), with
or without a call, the server becomes the new one on
the same process and pipes, with what the session's `initialize` said. If
the new binary fails its check, the server keeps serving, logs why once,
and does not try that file again. Sessions need no restart. To install by
hand, copy then rename (`cp argus ~/.local/bin/.argus.new && mv
~/.local/bin/.argus.new ~/.local/bin/argus`) rather than copying over the
binary. The registration and the permission rule name
the server and the installed path, not a version, and stay as they are. Each release keeps its
own index, built by the new binary before it takes over, beside the old one, which `argus gc`
later removes.

An answer given in between, by the old binary once the new one is
installed, starts with a line that says so: `argus 0.1.9 answered; argus
0.1.10 is installed and takes over shortly` (before the check has passed it
says "a newer binary"). Any other answer carries no version.

## What it answers

`find`, `grep` and `refs` list the project's own code first, then its tests,
then vendored code, each in path order, so an answer cut at its budget keeps
what matters most; the closing line counts what was cut and says how much of
it stands in tests and in vendored code ("22 more not shown, all in tests").
A file stands by its path alone. Vendored: under a directory named
`third_party`, `third-party`, `thirdparty`, `3rdparty`, `vendor`, `vendored`
or `node_modules`. A test: under `test`, `tests`, `testing`, `__tests__`,
`spec` or `specs`, or a file named `test_*`, `*_test`, `*_tests`, `*_spec`,
`*_unittest`, `*.test.*`, `*.spec.*` or `conftest`.

```
argus grep [-i] [-F] [-C n] [--path p] [--lang name] [--budget tokens] <pattern> [path...]
```

`grep` refreshes the index, reads only the files its trigrams admit, and
answers with matches grouped by file under a token budget (800 by default),
each labelled with the definition that holds it where the file has structure.
Paths and globs narrow it; with none it covers the directory it runs in.
The pattern is an extended regular expression, in which `|` is
alternation. A `\|` is a literal bar, as in an extended regular
expression. When the literal finds nothing, the pattern is read again as a
basic one, with `\|` as alternation, and the answer says so. `-F` (or
`--literal`, as the MCP tool names it) takes the pattern as plain text.
`-C n` (or `--context n`) shows n lines around each match; grep's `-A n`
and `-B n` show n lines after or before each match, in place of `-C` on
that side. A grep or refs that finds nothing names any `--path` that
matches no file.

```
argus map [--budget tokens] [file | directory]
```

`map` gives a file's outline: each definition with its line span and
signature, indented under what encloses it. Every structured language has
one (see Languages), as do Markdown (headings and their sections) and CMake
(functions, macros, targets, options); a cut outline keeps the outer levels that fit. A body a macro names,
such as GoogleTest's `TEST(Suite, Name) { ... }` or one whose call holds a
string, `TEST_CASE("name") { ... }`, is listed and labelled by the whole call
and found by its last plain argument, or else its string.

Given a directory, or nothing (the directory it runs in; at the root, the
project), `map` gives the tree: its files by language, then each
subdirectory with its file count and each file with its language and symbol
count, both with their principal symbols, the outermost definitions, types
first, then functions, then values, the most used first. Over the budget it
gives up the deepest files first, then the deepest directories.
A vendored tree is one line, its files counted and its directories named
(`third_party/  vendored, 134 files: tree-sitter/, ...`); `map` of the tree
itself, or of a directory inside it, gives it in full.

Where the project has an LLMS.yaml at its root, `map` of the project starts
with what it says: the project's name, kind, status, version and
description, then its components, each with its path, name and description,
and whether the index holds anything there. In the tree each component's
directory or file is marked with its name (`net/  27 files: ...
[Network]`), and `map` of a component's directory names it after the
heading. The file is read when `map` answers, so it is never stale, and
what it says is shown as data. A file that does not parse is one line,
`LLMS.yaml: not read: line 90: illegal map value`, and the tree follows.

```
argus find [--kind kind] [--lang name] [--path path] [--budget tokens] <name>
argus find --about <words> [--kind kind] [--lang name] [--path path] [--budget tokens]
argus find (--kind kind | --path path) [--lang name] [--budget tokens]
```

`find` says where a name is defined: whole names first, ignoring case, then
names beginning with it, then close matches; `name*` asks for the beginning,
and `Scope::name` narrows by the qualified name. Files of that name follow.

`find --about "retry backoff"` finds definitions by what they are about. It
ranks each definition by the words of its name (weighted most), its
comments, its enclosing scopes and its body, with identifiers split into
words and endings stemmed (`retrying` meets `retry`). Each file counts too,
by its path and the lines no definition holds. Definitions that hold every
word come first. The heading counts the matches, how many weaker ones it
left out, and any word that nothing holds. A name of several words is
taken as words, and so is a plain name that finds nothing, which the answer
says. With neither a name nor words, `find` lists the definitions of a kind
or under a path; a language alone is refused as too wide.

```
argus show [--path path] [--budget tokens] <name | path:line | path:first-last>
```

`show` gives source: each definition of a name with the comments above it,
bodies before declarations, or a span of lines with the definition that
holds them.

```
argus brief [--path path] [--budget tokens] <name>
```

`brief` gives what to know before changing a definition, in one answer in
place of a `find`, a `show` and two or three `refs`:

```
net::Session::open  method  net/session.cpp:3-6, net/session.h:7
  bool open(const char* peer)
  // Opens the session to `peer`.
  // False if it is already open.
callers outside the tests: 5 calls; 1 more matched by name only; 3 calls to other `open`s left out
  io/copy.cpp  copy 7
  net/dialer.cpp  connect 4, 5; retry 8
calls:
  log    not defined in the index
  check  net/session.cpp:7  net::Session::check
overridden in:
  net/tcp.h:5  net::Tcp::open
tests: 1 call
  test/session_test.cpp  TEST(Session, OpensOnce) 4
```

The heading names its places; then its signature and the comment above it,
four lines at most, never its body (`show` gives that). The calls are judged
as `refs` judges them. Those resolved to the definition are listed, a file a
line, under the definitions they stand in, with their line numbers; those
through a base type or matched by name only are counted in the section's
heading, and `refs callers` lists them. The calls in tests stand apart,
under `tests`; when there are any, the heading reads `callers outside the
tests` (`used outside the tests`), so that its count is not taken for
`refs`', which has them. `callers: none` and `tests: none` are said. A type, a field
or a constant has `used in`, counting every use, in place of `callers` and
`calls`, and a type has `implemented by`; a type and its own constructors
are briefed as one. A member has `overrides` and `overridden in`, by the
bases the index holds. The budget is shared among the sections, a short one
taking only what it needs, and a section cut short says how many it left
out. A name with several definitions is not briefed: the answer lists them,
and `Session::open` or `--path` narrows it to one.

```
argus refs [uses | callers | callees | implementations] [--path path] [--budget tokens] <name>
argus refs includes [--path path] [--budget tokens] <path>
```

The kind may also be given as `--kind callers`, as the MCP tool names it.

`refs` gives the uses of a name, or with `callers` only its
calls, grouped by file and labelled with the definition each is in; a line
holding more than one says how many, `(2 calls)`. Each use
is judged against the definitions the target names, in its own language
family only (C with C++, JavaScript with TypeScript), and never from the
project's own code to a definition only its tests hold, and a call by
name only to something that may be called, by what is written: the
declared type of its receiver, its qualifier, the definition it stands in,
and the files its file includes or imports. In C and C++ a receiver is
followed along its chain (`_p.felled.restore()`, `self->_store->unlock()`,
`services_->live_api().handle()`, `keepers[0]->tend()`): each field's
declared type, each method's return type, a container's element, what a
smart pointer holds, and a local declared `auto`, a lambda's `[x = e]` or a
range-for's element taken from what it is initialised with. The answer gives
the uses resolved to the target first, then, under `matched by name only:`,
those the text could not decide (a receiver whose chain passes through a
template's own parameter, say), and its heading counts the uses of other
definitions of the name, which it leaves out:

```
1 call to net::Session::open  (net/session.h:5); 1 more matched by name only; 2 calls to other `open`s left out
```

A member a type inherits and does not declare again is its base's, so a
use on the deriving type resolves to the base's definition. A use on a base
type reaches an override only where the call is dispatched, which the text
does not say: an override's answer lists those apart, under `through a
base:`, between the resolved and those matched by name only. A name with no
scope takes the best judgement over every definition of it, and its resolved
uses are grouped under the definition each resolves to (`to
dannan::Founding::stop  (dannan/founding.h:40):`). A receiver takes its type
only from definitions in its own language, and a shell function's scope is
its file: a call is to its own file's function, else to a sourced file's.
So is that of a JavaScript or TypeScript module's top-level declaration it
does not export: no other file can name it, and a file holding its own
declares the name for itself. A declaration is exported where it is made or
by a statement of its own (`export default Scene`, `export { a, b }`). Two
modules' exported declarations of one name are one definition with two
places; a path given to brief leads the head with the place under it. With one definition of the name, the uses the rules rule out are counted as
"something else named" it, not as another definition's. A scoped name whose
scope the index holds as a type without that member is a miss, answered with
the type's members; a name the index does not define at all is matched by
name alone, and the heading says so. Nothing
here is a compiler: overloads, templates and argument-dependent lookup are
not followed, and an include is resolved by its path.

With `callees` it gives, for each definition of the name (narrowed by
`--path` or a scoped name), the names called inside it, with the lines each
is called on and the definition the calls resolve to; a call through a base
gives `through a base:` and the overrides it may reach, never one of them
alone; where the text cannot decide, `by name:` and the candidates; or "not
defined in the index".

With `implementations` it gives the classes, structs, interfaces and impls
that name it as a base or an interface, by file, each with its signature;
the base is matched by its last part, and a scoped name on both sides must
agree. With `includes` it gives each include, import, `mod` or `source` in
the structured languages that names the file at the path (given from the
current directory), resolved by path alone as the language would look for
it: beside the file, then as a path from any directory of the tree. Search
paths a build sets and a package's own modules are not known, so a bare
JavaScript specifier names no file.

Paths in the answer are relative to the root. Finding nothing is a success
("no matches", exit 0); a pattern it cannot parse exits 2 and says why. The
plan is in `TODO/ACTIVE.md`.

```
argus gc
argus gc ~/src/old-project
```

`gc` removes the indexes of roots that no longer exist, of roots no command
has used for 30 days, and any a writer left before its first manifest; an
index another process is writing is left, and an older release's
directory goes once it holds nothing. Given roots, it removes their
indexes and no others.

## What the answers mean

Argus is a fast map of the code and a labelled text search over the
working tree, with references worked out from the source text alone. It is
not a compiler: it runs no build and no preprocessor, and knows a type only
where the text writes it. Agreed with the sessions that use it, 2026-12-30.

- `map`, `show`, `find` by name and `grep` are exact for the indexed
  working tree and never stale. Trust them as you would a read or a grep.
- A resolved reference ("N calls") was decided from the text: the
  receiver's written type, the qualifier, the scope, the includes and
  imports. Trust it. Where a name has more than one overload and the
  arity or qualifier does not tell them apart, the headline says the
  overloads are merged. A wrong resolved answer is a bug of the first rank.
- "matched by name only" means possible, not found: a labelled grep.
  When the answer must be complete (a deletion, a signature change),
  confirm it with grep.
- "local", "not defined in the index", "outside the index" and "through a
  base" mean what they say; two or more callees not defined in the index
  (the standard library's, mostly) share one closing line. Close matches
  on a miss are guesses.
- `find --about` gives ranked guesses.

What it will not do: expand macros in general (test macros of the
`TEST(suite, name)` form are read as tests), choose an overload by type,
infer templates and generics past an explicit argument, or read git
history (`history` is planned). Other roots come with the root argument.

What it owes: never wrong without a mark; headlines that cannot be
misread; fixes in order: wrong answers with no mark and regressions
first, then gaps the text can decide, then noise; a tagged release for
each group, which running servers pick up with no restart.

## Where it keeps things

The index of a root (the nearest git root, or the directory itself) lives in
`$XDG_CACHE_HOME/argus/` or `~/.cache/argus/`, one directory per root
under a directory for the index format and the release (`f1.1.6-0.1.10/`);
nothing is written into the repository. Every release starts a new one,
so no change in how a release reads the code can leave it answering from
another's parses, and servers of two versions on one tree each keep their
own index rather than rebuilding each other's; `argus gc` removes an old
release's indexes once they have gone unused for 30 days, and its
directory once it is empty. The configuration, which need not
exist, is `~/.config/argus/config.yaml`:

```yaml
exclude: [vendor]            # excluded under every root
max_files: 200000            # the bound on a root's file set
roots:
  /path/to/big/repository:
    exclude: [third_party, build/fetch]
allow: [/path/to/src]        # where a call's root may lie, beyond the session's own
trees:                       # names a call's root may give
  big: /path/to/src/big
```

Each tool takes `root`, and each command `--root <path | tree>`, to
answer from another tree: a path, absolute or from the session's
directory, which goes to the top of its git work tree (a worktree
counts), or the name of a tree in `trees:`, taken as the directory it
names. A directory its work tree ignores (an extract under `build/`,
say) is in no work tree and is its own root, as a directory under no
`.git` is. A root inside the session's own (its worktrees) is always taken;
any other must lie inside a prefix of `allow:`, links resolved first,
and is refused otherwise. The answer's paths, and its `path` filters,
are then from that tree's top, and its first line names the root and
its HEAD (`root /path/to/src/big at main 1a2b3c4`). A server keeps the
indexes of up to four other roots open, the least recently used closed
first, and refreshes each on its call; there is no other process. The
call log records the root each call answered from.

Every call, over MCP or on the command line, appends one line to
`<cache>/argus/calls/<date>.tsv`. The line holds the time, the session,
how the call came (`mcp` or `cli`), the root, the tool, its milliseconds,
the answer's bytes, the exit status, and its arguments (each cut at 200
bytes). It also holds marks: `empty`, `fallback`, `name-only`, `stale`.
A file stops growing at 8 MiB, and files older than 7 days are removed.
The log exists for measuring Argus; the status line counts from it.

## Languages

Definitions and references: C, C++, JavaScript with JSX, TypeScript with TSX,
Rust, Python, and shell (sh, bash, zsh, all read with the Bash grammar).
Outlines: Markdown and CMake. A CMake target is also referenced where a
target command (`target_*`, `add_dependencies`, `set_target_properties`)
names it; a build with one target of the name resolves those uses to it.
Full-text search covers every other text file; binary files are left out.

Names are qualified as each language writes them: `Session.send` in
JavaScript, TypeScript and Python, `net::Session::open` in C, C++ and Rust.
A Rust `impl` is named by its type. Signatures keep `export`, `declare` and
decorators; a definition's lines start at its attributes or decorators, with
its doc comment above them. In JavaScript and TypeScript a variable counts
as a definition when it holds a function or is exported; every command a
shell script runs counts as a call.

## By hand, in Claude Code

`/argus` runs a verb and shows its answer as printed: `/argus` or
`/argus index` builds or refreshes the index, and `/argus status`,
`/argus find Session::open`, `/argus refs callers Session::open` and the
rest take what the command line takes. It is a user skill that
`argus setup claude` writes; Claude runs the command, with only that
command allowed, so it costs a turn. Only you can start it.

With `argus` on the `PATH`, a line that starts with `!` at Claude Code's
prompt runs it in the session, from the project's directory, and its answer
lands in the conversation:

```
! argus index
! argus find Session::open
! argus brief Session::open
! argus refs callers Session::open
! argus grep -i "retry after" src
```

No command has to be run first: every verb brings the index up to date
before it answers, and `index` does only that.

## MCP

```
argus mcp
```

serves one session over MCP on stdin and stdout, newline-delimited JSON-RPC
2.0 (protocol versions 2025-06-18, 2025-03-26 and 2024-11-05), until the
client closes the stream; logs go to stderr. Its tools are the verbs above,
with their options as arguments: `map` {path}, `find` {name, about, kind, lang,
path}, `show` {target, path}, `brief` {name, path}, `refs` {target, kind,
path} and `grep`
{pattern, literal, ignore_case, context, lang, path}, each with an optional
`budget` in tokens. `kind`, `lang` and `path` take a string or an array of
them. Paths are taken from the directory the server was started in, as the
command line takes them from its own. Every call brings the index up to date
first. A question that cannot be answered (a path outside the project, a
pattern that does not parse) is the tool's error, with the reason; an
argument a tool does not take is refused as invalid params.

To register it with Claude Code for every project:

```
claude mcp add --scope user argus -- argus mcp
```

Each server keeps a record of its calls beside the index
(`<store>/sessions/<pid>`), naming the process that started it: the Claude
Code session. Records of earlier days are removed when a server starts.

## Status line

```
argus statusline
```

reads the JSON Claude Code gives a status line command on stdin and prints
two lines, such as:

```
Opus 5.5 · argus · develop · 38% context
argus · 271 files indexed · 3 calls this session · 3 today
```

The second says whether the project has an index ("no index yet" until the
session's server has built it, a moment after the session starts), the calls this session's server has answered ("not
serving this session" when none runs), and the calls every session has made
on this project today. It refreshes nothing and writes nothing; it finds its
session's record as the one whose parent is its own nearest ancestor. It
ends within a second whatever the store is doing: past that it prints
`argus: status line timed out` and exits.
`argus setup claude` turns it on for every project; to use it in one
project only, in that project's `.claude/settings.local.json`:

```
{ "statusLine": { "type": "command", "command": "/Users/you/.local/bin/argus statusline", "refreshInterval": 10 } }
```

## Building

Needs a C++20 compiler, CMake 3.24 or later, Ninja, yaml-cpp, and GoogleTest for
the tests. tree-sitter and its grammars are vendored in `third_party/`.

```
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DARGUS_BUILD_TESTING=ON
cmake --build build/release
./build/release/argus_tests
cmake --install build/release
```

On macOS with MacPorts, add `-DCMAKE_PREFIX_PATH=/opt/local`.

## Licence

GNU GPLv3; see `LICENSE`. The vendored code keeps its own licences, listed in
`third_party/README.md`.

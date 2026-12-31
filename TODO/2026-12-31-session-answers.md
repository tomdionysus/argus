# The sessions' answers on probabilistic results

The questions are in `2026-12-31-session-questions.md`, sent 2026-12-31
to 22 sessions. Answers came direct to this session, by number.

Answered (19): Nightcap, Louhi, Corvus Radioberry, Kvasir, Anghammarad,
Ilmarinen, T.O.M.S, Tenkai, Aonbharr, Dagda, tomcully.com, the LDC,
Tir ML, Macha Phone Client, Corvus LoRa, Forest Quest, and later Macha,
Dannan, Miach (their answers are in "The later three" below; the counts
in the tables are of the first 16).

Not yet (3): AthenaSIP Server, Lugh, Mimir.

Short names below: NC, LO, CR, KV, AN, IL, TO, TE, AO, DA, TC, LDC, TM,
MP, CL, FQ.

## Per question, every split

**0. Use.** Every code query, daily: NC, IL, TE, DA, TC, TM, FQ (7). A
little: LO, KV (first use today), AN, TO, AO, LDC, CL (7). None yet: CR
(indexed today), MP (2).

**1. Numbers or bands.** Both, 16 of 16; nobody wants one alone.
- Band first, the number beside it: 13 (NC, LO, CR, KV, AN, IL, TE, AO,
  DA, LDC, TM, MP, CL). TM and MP: the number small.
- Number first, band word beside it: TO, FQ (the number for sorting).
  TC: the band decides, the number says whether to sample.
- Would act differently on 0.11 and 0.35: TO, TC (below about 0.2 skip
  unless it is the only lead or completeness is needed). Would not: 11
  (LO, KV, AN, IL, TE, AO, DA, TM, MP, CL, FQ). Not said: NC, CR, LDC
  (the number matters near a band's edge, or to report on).
- The line that matters is "may I act without checking": IL; DA puts it
  at about 0.9. Three bands named by TM and TE: certain (no check),
  likely (check if the change is destructive), possible (always check).

**2. An uncertain line.** All 16 check it (show, Read or grep) before a
change. TM, AN and TC act on it unchecked only to look further or when
completeness does not matter. Share of name-only hits found right:
- FQ: 1 in 20 under `Keeper::tend` (C++, a common verb, other arities
  and TS calls mixed in); 10 of 10 under `WorldKeeper.load` (TS, few
  definitions).
- TC: about 1 in 4 (`Repository::apply`, 26 name-only: the 17 in
  library.cpp real, `Store::apply`, a prism line and a test's
  RedisStore not).
- LO: about a third (`commit` across store::Store and
  dagda::RegisterSpace). KV: a third to a half (open, read_table, stop
  in fakes and adapters; under basemind).
- AN, IL, AO, DA: about half (`Changed`; `useApi<IlmarinenApi>()` right
  but unknowable; `TenantSpace::write` pulling the fakes' writes;
  `import_history` overloads in tests).
- MP: about 7 in 10 (wrong on read, get, start). TM: about 3 in 4
  (`refs implementations Search`: three by name, all right, should have
  been resolved). NC: about 5 in 6 (wrong: Reader/Writer in
  read_player, case 65). TE: about 9 in 10 for blit; wrong: resolve ->
  tools/shadows.ts:45, close -> 24 unrelated.
- CR: most right, wrong on open, read, reset, start; no count. TO, LDC,
  CL: too few to say.
- FQ's point, borne out by the spread (1 in 20 to 10 in 10): one
  probability for "name only" would mislead. Its inputs are the
  language, how many definitions share the name, and whether the arity
  matches.

**3. Listed by default.** List above a threshold, count the rest with
one line saying how to ask: 14. Count only, listing above a stated
threshold if it fits: KV, IL.
- Threshold named: about 0.2 (TO, FQ); "likely or better" (NC, AO).
- The hint gives the exact argument: TE, LDC.
- A completeness question (callers, implementations) lists everything:
  TM; TC wants a flag for it; DA asks for the low groups when hunting a
  race.
- When nothing is above the threshold, list the best group anyway: FQ
  ("no calls" plus a count hid the one real caller).

**4. The budget.** The least likely groups go first, whole: 16 of 16.
Say what was dropped: DA, TC, LDC.

**5. The basis.** "prior" on unmeasured groups only: 13. The same, plus
n when it is small (under 30): FQ. n on measured groups and "prior" on
the rest: DA (a p resting on n 3 means something different), TO. AO: n
on request.

**6. Two plugins, one place.** One line naming both: 16 of 16 (two
groups read as two findings and double the tokens; IL: agreement is
itself evidence).

**7. A fault.** A wrong result in a class called exact: 16. A class
whose rate on my tree is far from its number: 16 (AN ranks it lower).
How far: off by a band (AO, CL); under 0.8 where 0.97 is claimed (IL);
outside twice the stated error (TM); "typed 0.97" wrong 1 in 5 (TE).
Added:
- a silent omission, a file or language skipped with no mark: LO, CR,
  AN, AO, MP;
- a stale index or the wrong checkout answering silently: KV, IL, CL;
- a miss, the true answer absent from a class that claims to be
  complete or from every group: TO, DA, TC, FQ;
- a headline count that contradicts the listing or another verb: NC,
  TE, TC, FQ;
- a wrong result called resolved, typed or certain: TM, FQ, TC, TE;
- a group label that misleads (merged overloads as one target): TM;
- a result with no class, and a cut that does not say it was cut: LDC.

**8. Verdicts.** One line when I happen to check: 16 of 16; none will
check in order to feed the numbers (TC, TM, TE say so). Faults always:
CR, AN, IL, TO, TE, DA, TC, LDC, FQ. Batched into the usage note: NC,
DA, TM. It must be one cheap call with no session state: LO, KV, CR,
IL (`argus verdict <answer-id> right|wrong`), TO, AO, MP, CL, FQ.

**9. Text or data.** Text always: 7 (NC, LO, AN, TE, LDC, TM, MP). Text,
JSON rarely for a scripted count or sweep: 9 (CR, KV, IL, TO, AO, DA,
TC, CL, FQ). Nobody wants JSON by default.

**10. Beyond code search**, by theme (a session may be in several):
- History: the commit and why, a symbol at a tag or ref, what changed
  between two refs or branches: 13 (NC, LO, CR, KV, IL, TE, AO, DA, TM,
  MP, CL, AN, LDC).
- Which tests cover this, through fixtures and any call depth, and
  their last result: 11 (NC, LO, KV, IL, AN, AO, DA, TC, LDC, TM, FQ).
- Routes: what answers or guards a route, which client code calls it:
  5 (IL, TC, MP, TO, AN).
- The IoC or convention check as a query: 5 (LO, KV, TO, TE, FQ).
- A config key: where read, parsed, defaulted and documented: 4 (TO,
  TC, TM, MP).
- The plan entry, decision or design section behind this code: 4 (DA,
  MP, CL, AN).
- Which builds, compilers or CI steps cover a file: 3 (CR, AN, AO).
- Across repositories or languages: the C++ counterpart of a TS method
  and its parity digest (FQ); parsers of a reply shape in sibling repos
  (CL); a symbol across pinned versions of a sibling (LO).
- A data file to the code or tool that reads or made it: 2 (NC, TE).
- One each: locks held and their order (DA); a gateware signal traced
  to its pin (CR); private names in tracked files (LDC, AO).

**11. Files that go unanswered.**
- Markdown, which plan, decision or doc section names this symbol,
  file:line or key: 14 (all but CR, TM).
- CMake, which target compiles this file, with which options and
  defines, which test target: 12 (LO, KV, AN, IL, TO, AO, DA, TC, LDC,
  TM, CL, FQ).
- YAML, which code reads this key, which CI job runs this step: 12
  (LO, KV, AN, IL, TO, TE, AO, DA, TC, LDC, CL, FQ).
- Shell, which step runs which binary with what flags, what a script
  calls and writes, which host it touches: 11 (LO, KV, AN, IL, TO, TE,
  AO, DA, LDC, TM, CL).
- JSON, which code reads this key, openapi schemas, package.json: 7
  (NC, LO, AN, TE, TM, MP, FQ). TE: a 1.3 MiB level is too large to
  parse today.
- TSX to the server route its fetch reaches: 3 (TO, AO, TC).
- Others: SystemVerilog and Verilog, .qsf/.sdc, .dts, Debian packaging
  (CR); sdkconfig and partition CSVs (CL); GLSL .comp (TM); Kotlin and
  Gradle (MP); SQL and recorded answers (KV).

**12. A plugin that failed.** Answer with the rest and say in one line
which failed and why: 16 of 16. With how to retry (TE); at the top
(FQ). A silent drop-out is the worst case (TO, DA).

**13. New verbs.** One `ask` tool beside the six: 16 of 16, for the
token cost. `ask` must be able to list its verbs: TC, FQ.

## The later three (Macha MA, Dannan DN, Miach MI)

They change no majority. With them: questions 4, 6, 12 and 13 are 19 of
19; question 1 is 19 of 19 for both (band first 16); question 3 is 17 to
list above a threshold; question 5 is 16 for "prior" only.
- 0: all three use it for every code query. DN: the CLI in worktrees,
  because MCP sees only the main checkout, which sits at an old commit.
  MA: frozen trees under build/scratch are not indexed.
- 1: bands to act on, the number beside (DN, MA) or on request (MI). DN
  and MI would not act differently on 0.11 and 0.35.
- 2: all check. Most right, uncounted; wrong on common names (stop, run
  about half for DN; run, place, check overloads for MI). MA:
  `off.handle` at test_live_channels_api.cpp:491 name-only and right.
- 3: threshold about 0.3 (DN).
- 7: added faults: a miss with nothing marking the answer as possibly
  incomplete (MA: refs missing init-list constructor calls); a missing
  result where text search finds the definition (MI); `map` of a file
  that does not exist saying the index holds nothing, not "no such
  file" (DN, a case for the backlog); a wrong resolved ref (MA). MA: a
  rate far from its number is a report, not a fault.
- 8: one line when checked, one call (all three); every fault (MA).
- 9: text; JSON only for scripted checks (MA, MI).
- 10: tests covering a function, line or branch, with runner names and
  shell gates (all three; with the first 16 that is 14 of 19); history:
  blame with branch containment, definitions changed between two revs,
  the commit, session and plan entry (all three; 16 of 19); the CMake
  target and options (DN); whether a span is unique in its file, with
  its enclosing definition (MA); which CLI flags reach a function (MI).
- 11: CMake, shell, YAML and Markdown from all three (CMake 15, YAML
  15, shell 14, Markdown 17 of 19); Verilog instantiation (MI, with CR).

## Said without being asked

- Worktrees, other checkouts and git refs: 9 of 16. The MCP server
  answers from the main checkout while the work is in worktrees under
  `build/`, so the CLI or git grep is used there (KV "wanted most", AN,
  IL, DA, TM); other branches' tips (AO); sibling trees and a linked
  library outside the root (LO, MP, CL). A root named in the call is
  built and ships with 0.2.0; a git ref is not.
- T.O.M.S's ACTIVE.md and Corvus LoRa's HANDOFF still name basemind.

## The follow-up: will probabilities improve the work

Tom asked for the sessions' own view. Sent through the LDC to all 22:
better, same or worse on (a) quality, (b) speed, (c) tokens, against
today's marks, and the one change that would help more. 18 answered
(all of the 19 but Dannan); AthenaSIP Server, Lugh and Mimir not yet.

- **Quality: same, 15.** Better, a little: 3 (LO: a low band says which
  to check; TO: only if measured on its tree; FQ: a counted low group
  stops the "no calls" miss). Worse: 0. The reason given by nearly all:
  "I check every doubtful hit before an edit either way"; TM and TC:
  their wrong answers and misses were unmarked or never found, which a
  number does not show.
- **Speed: better, mostly "slightly", 17** (skip the check on a high
  band, "one or two calls a lookup"; FQ only if measured by language
  and name). Same: 1 (LO).
- **Tokens: worse or slightly worse, 12; same or worse, 5; same, 1
  (TO); better, 0.** Numbers, sample sizes and class headers on every
  group cost more than the checks saved, unless low groups are only
  counted and the default stays compact.
- **What would help more than probabilities:**
  - the tree the work is in, worktrees, refs, sibling and linked trees,
    named in every answer: 10 (DA, KV, TM, IL, AO, AN, LDC, LO, MP, MA);
  - resolving more so that less is "by name" at all, receiver types
    through locals, `new`, typed parameters and fields, make_shared,
    captures, init lists: 4 (TE, NC, TC, FQ), with MA and DA asking for
    a list that says whether it is complete;
  - other file kinds and the links across them: 4 (CR gateware and
    device tree; TO which C++ reads a YAML key and which TSX a state
    field; CL sdkconfig, partitions, the design section behind a
    symbol; MI refs through CLI flags, shell and CMake).

Tom's rulings on it are 14 to 17 in the plan: release the built root
argument now as 0.1.11; history as the proof plugin; bands only in
answers, with calibration kept and the sessions told to send verdicts;
a git ref as scope in 0.2.0.

## Later still: Lugh (round and follow-up), Dannan (follow-up)

The round is now 20 of 22 and the follow-up 20 of 22; AthenaSIP Server
and Mimir have answered neither.
- Lugh, the round: with the majority on 1 (band, number beside; 0.11 and
  0.35 both "check it"), 2 (checks every name-only hit; no count yet),
  4, 5, 6, 7, 8, 9 (always text), 12, 13. On 3: count only, listing
  above a threshold for callers before a change (count only is now KV,
  IL, Lugh). 10: history by symbol per branch and who calls it on
  another branch; whether a commit is compiled and tested anywhere;
  what the IoC check would say of a file. 11: CMake, Markdown plans,
  shell gate scripts.
- Follow-up, Lugh: quality same, speed better, tokens worse unless low
  groups are only counted; more help: worktrees and branches. Dannan:
  quality same, speed slightly better, tokens slightly worse; more
  help: MCP following the session's working directory, so it answers
  for the worktree (today the main checkout, at a stale commit).
- Follow-up totals of 20: quality same 17, better 3; speed better 19,
  same 1; tokens worse 14, same or worse 5, same 1; "the tree I am in"
  named as the greater help by 12.

## What it asks of the specification (this session's reading)

1. Render the band, then the number. Three bands, with a stated line
   above which a result may be used unchecked (about 0.9).
2. "Name only" cannot be one evidence class with one number. It needs
   inputs (language, definitions sharing the name, arity), so a class
   may be subdivided by the plugin and each part measured.
3. Default: list above the threshold, count the rest with the exact
   argument that lists them; a completeness flag; never an empty answer
   while a lower group holds something.
4. The budget drops whole groups from the least likely up, and says so.
5. "prior" marked; n on request, or when small.
6. The harness joins results at the same place into one line naming
   each plugin, without combining their probabilities.
7. The conformance test covers the added faults: every result has a
   class, counts agree with listings, skips and cuts are said.
8. A verdict verb: one call, an answer id, no session state.
9. Text by default; JSON on request.
10. Order of plugins: history and test coverage are asked for more than
    any language; markdown, cmake, yaml and shell by most. The plan has
    `history` and `yaml` as later: a question for Tom.
11. A failed plugin costs one line, never the call.
12. One `ask` tool; it lists its verbs.
13. A git ref as scope, beside a root: a question for Tom.

# Benchmark lookups

Real lookups sent by the sessions, each with its true answer, for the
benchmark (I1): Argus against grep plus Read, for time, bytes, tokens and
whether each answer was right, rerun with every tag. A lookup names its
project and revision so that its answer stays true.

## Dagda 1: callers of a method, one through a pointer

- Project: /Users/tom/devroot/dagda, worktree build/wt-spacerefs, c067b315.
- Question: who calls `dagda::Node::report_data_health`?
- True answer: two calls, both in `Node::open`: dagda/node.cpp:487
  `report_data_health();` and :458 `hold->node->report_data_health()` in a
  guard lambda, `hold->node` a `Node*`. The declaration is node.h:795.
- 0.1.6: 487 resolved, 458 by name only (a gap; a typed read decides it).

## Dagda 2: a concept, asked in words

- Project: /Users/tom/devroot/dagda, worktree build/wt-spacerefs, c067b315.
- Question: which code takes many mutexes at once, one per stripe, while
  objects are committed?
- True answer: `dagda::store::ObjectLocks::lock` (a span of ids),
  dagda/store/object_lock.h:194-200: sorts the stripes, takes each mutex
  into `_held`, at most 32.
- 0.1.6: `find --about` ranked it 23rd; `grep _held.emplace_back` finds it
  at once.

## Dannan 1: callers of a method, prod and tests

- Project: /Users/tom/devroot/dannan, worktree build/wt-row1 (git-ignored
  from the main root: the CLI there, or the root argument), d42b7590.
- Question: who calls `dannan::placement::RosterDriver::stop`?
- True answer: 6. dannan/node.cpp:1646 (Node::stop), dannan/placement/
  roster_driver.cpp:148 (the destructor), dannan/test/
  placement_roster_driver_test.cpp:266, 277, 284, 297.
- 0.1.6: exactly right.

## Dannan 2: tests through a unique_ptr member

- Project as Dannan 1.
- Question: which tests call `dannan::agree::Agreement::stop`?
- True answer: dannan/test/agree_stop_test.cpp:71, 74, 86, each
  `owner.agreement->stop();`, `Owner owner;` holding
  `std::unique_ptr<Agreement> agreement`.
- 0.1.6: "tests: no calls; 128 matched by name only" (gap, (b)).

## Tenkai 1: tests of a method

- Project: /Users/tom/devroot/tenkai.
- Question: which tests call `GameEngine.addAsset`?
- True answer: 2, spec/GameEngine_spec.ts:220 and :317, on `x1 = new
  GameEngine()` (lines 218 and 315).

## Tenkai 2: a local, not a definition

- Project: /Users/tom/devroot/tenkai.
- Question: what does `resolve` at lib/ServerFinder.ts:150 (in
  ServerFinder.open) refer to?
- True answer: the parameter of the arrow passed to `new Promise((resolve)
  => ...)` at lib/ServerFinder.ts:138; a local. tools/shadows.ts:45 is
  wrong (was, before 0.1.7).

## Tenkai spare: importers of a file

- Question: which files import lib/Asset.ts?
- True answer: 6: examples/golden-axe/src/GameAssembly.ts:9,
  examples/golden-axe/src/StageFactory.ts:7, index.ts:4,
  lib/GameEngine.ts:3, spec/Asset_spec.ts:2, spec/GameEngine_spec.ts:9.

## Macha 1: a caller through a returned reference

- Project: /Users/tom/devroot/macha.
- Question: who calls `macha::LiveApi::handle` outside tests?
- True answer: one, src/service/service.cpp:271 (Service::handle_http,
  `services_->live_api().handle(request)`; `LiveApi&
  NodeServices::live_api()` at src/service/node_services.hpp:175). In
  tests: tests/test_live_api.cpp:75 (Rig::ask). At 156bbe89, the pinned tree:
  service.cpp:264 and node_services.hpp:174.
- 0.1.6: name-only (gap, (b)).

## Macha 2: a test by its macro name

- Project: /Users/tom/devroot/macha.
- Question: where is the test
  test_a_session_is_its_accounts_and_its_stream_the_capabilitys, and in
  which binary and suite?
- True answer: tests/test_live_api.cpp:219, `MACHA_FAST_TEST("live_api",
  ...)`, suite live_api, binary macha-tests.
- 0.1.6: "no definition named" (gap, (b) by the LDC's ruling).

## Ilmarinen 1: a text question across a sibling root

- Project: /Users/tom/devroot/dannan.
- Question: where does the key custody read its credential from systemd's
  credentials directory?
- True answer: key_custody.cpp:102-107, `$CREDENTIALS_DIRECTORY`,
  overridable by `--cluster-custody-credentials-dir`.
- grep `CREDENTIALS_DIRECTORY -C 3` answers it in one call.

## Ilmarinen 2: a caller through a generic hook

- Project: /Users/tom/devroot/ilmarinen, worktree build/wt-plugin.
- Question: who calls `IlmarinenApi.whoami` (admin/app/api.ts:16)?
- True answer: one, Layout in admin/app/screens.tsx:27, through `const api
  = useApi<IlmarinenApi>()` at :26.
- 0.1.6: name-only (gap, (b)).

## Ilmarinen spare: a negative answer

- Project: /Users/tom/devroot/ilmarinen.
- Question: does anything start a real ilmarinend end to end?
- True answer: no; only the tools_ilmarinend test runs the binary, to
  check flags (grep `ILMARINEND_BINARY`). find --about gave 9 unrelated.

## Forest Quest 1: C++ callers among many same-named

- Project: /Users/tom/devroot/forestquest.
- Question: which C++ code calls `forestquest::game::Felled::restore`
  (forestquest/game/felled.cpp:101)?
- True answer: forestquest/test/game_villagers_stores_test.cpp:1077,
  forestquest/test/fixtures/digests.h:1919 and, at 1acaea3,
  forestquest/game/restored.cpp:643 (`_p.felled.restore(...)`, `Parts::felled`
  a `Felled&`, forest.h:154).
- Note: the test files were uncommitted at the time (N4a).

## Forest Quest 2: callers through pointers and a base

- Project: /Users/tom/devroot/forestquest.
- Question: who calls `forestquest::game::Groundkeeper::tend`
  (forestquest/game/groundkeeper.cpp:25)?
- True answer: forestquest/test/game_groundkeeper_test.cpp:66 and :144,
  forestquest/test/fixtures/digests.h:4421 (`keeper->tend(spots)` in a
  range-for over unique_ptr), and through the base `game::Keeper`
  (forest.h:74) at forestquest/game/forest.cpp:228, Forest::rules,
  `_p.keepers[place]->tend(held[place])`, `keepers` a
  `std::span<Keeper* const>` (forest.h:147). At 1acaea3, the pinned tree:
  the test's :66 and :146 and digests.h:4566.
- 0.1.7: 4421 and 228 name-only (gaps, (b)).

## tomcully.com 1: callers through shared_from_this

- Project: /Users/tom/devroot/tomcully.com.
- Question: every caller of `tomcully::content::Repository::apply`
  (src/content/repository.cpp:157)?
- True answer: 17, all in src/content/library.cpp, each
  `self->_repository->apply(...)`: 290, 313, 337, 353, 387, 413, 458, 504,
  616, 664, 691, 755, 777, 804, 874, 907, 932.
- 0.1.6: "no calls; 26 matched by name only" (gap, (b)).

## tomcully.com 2: one caller through an init-capture

- Project: /Users/tom/devroot/tomcully.com.
- Question: every caller of `tomcully::store::Store::unlock`
  (src/store/store.h:106)?
- True answer: one, src/store/write_queue.cpp:82 (WriteQueue::_run,
  `self->_store->unlock(...)`, `[self = shared_from_this()]` at :72,
  `_store` a `std::shared_ptr<Store>`, write_queue.h:66). The overrides
  RedisStore::unlock and FailingStore::unlock are not calls.
- 0.1.6: "no references; 1 matched by name only".

## Nightcap 1: TS callers

- Project: /Users/tom/devroot/nightcap_example.
- Question: what calls `Town.along` (common/Town.ts:242)?
- True answer: 8: src/Streets.ts:89, tools/TownPreview.ts:78,
  spec/Town_spec.ts:165-169 and 179.
- 0.1.6: exact.

## Nightcap 2: uses of a TS type

- Project: /Users/tom/devroot/nightcap_example.
- Question: where is the type `Loop` (common/Town.ts:47) used?
- True answer: common/Town.ts:110, 221, 242, 255; src/Streets.ts:8
  (import) and :20; spec/Town_spec.ts:9 (import), 32, 37, 164.
- 0.1.6: exact.

## AthenaSIP 1: a Lua function

- Project: /Users/tom/devroot/athenasip.
- Question: where is `std.focus_for` defined and what calls it?
- True answer: scripts/athenasip/standard.lua:57; called at :86 and :124.
  No C++ calls it.
- 0.1.6: "no definition named" (no Lua outline, gap).

## AthenaSIP 2: a caller through auto and optional

- Project: /Users/tom/devroot/athenasip.
- Question: who calls `athenasip::types::TrunkFocus::serves`
  (src/types/trunk.h:33)?
- True answer: one, ProvisioningAPI::_subscriber_config at
  src/api/provisioning_api.cpp:739 (`focus` from `trunk.focus()`, a
  `std::optional<TrunkFocus>` in an `auto`).
- 0.1.6: name-only, the right site (gap).

## AthenaSIP 3: one type name in several files

- Project: /Users/tom/devroot/athenasip.
- Question: who calls `athenasip::push::ApnsPushService::configure`?
- True answer: tests/push/apns_push_service_test.cpp:95
  (`Fixture::configure_with`, `service->configure(...)`) and :186
  (`fixture.service->configure(...)`); through the base PushService,
  src/cli_check.cpp:61 and src/main.cpp:96. Each push test has its own
  `struct Fixture` whose `service` is a different class
  (`std::shared_ptr<ApnsPushService>` at :82, `FcmPushService` at
  fcm_push_service_test.cpp:108, `WebpushPushService` at
  webpush_push_service_test.cpp:38), so fcm_push_service_test.cpp:125 and
  webpush_push_service_test.cpp:46 are not calls of it.
- 0.1.9: wrong, both resolved to ApnsPushService (the first `Fixture`'s
  field was taken; Macha's `Rig`, the LDC asked for the lookup). 0.1.10:
  right.

## Tir ML 1: a concept, asked in words

- Project: /Users/tom/devroot/tir-ml, worktree build/scratch/search,
  6169806.
- Question: how are the invented name words split between training and
  held out, and what share goes to held out?
- True answer: split_names, cornelius/corpus/world.cpp:675-686: names
  counted real_count times or more are rejected; then every
  kHeldOutEvery-th kept name (4, cornelius/corpus/world.h:49) goes to
  held out, the rest to training.

## Tir ML 2: one overload's behaviour and callers

- Project as Tir ML 1.
- Question: does `text::split_words`, the search.h overload, keep a word's
  case, and who calls that overload?
- True answer: no, it folds ASCII to lower case (tirml/text/search.cpp:110
  calls each_word, 36-50, lowercasing at 43). Its callers:
  cornelius/corpus/world.cpp:656 (NameCounts::count) and
  cornelius/test/cornelius_world_job_test.cpp:217. The splitter overload's
  calls are not answers.
- 0.1.7: 8 resolved, 6 of them the other overload (rank (a)).

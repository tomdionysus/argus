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

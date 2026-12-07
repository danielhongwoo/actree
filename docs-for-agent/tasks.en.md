# Task board

*This is the English translation of the Korean original [tasks.md](tasks.md). On any divergence the Korean wins.*

The actionable to-do list for `actree` - the granular layer below the
[`prd.md`](../docs/requirements/prd.en.md) roadmap. It tracks what is in progress, recently done,
and queued next.

- Big-picture scope lives in [`prd.md`](../docs/requirements/prd.en.md); settled decisions in
  [`decisions.md`](../docs/decisions.en.md); undecided design in
  [`design-backlog.md`](../docs/design-backlog.en.md).
- "Done" lists only recent milestones for a quick progress view; the full,
  authoritative record is git history and `decisions.md`. Trim old entries
  rather than letting the list grow without bound. Each entry notes its gate
  evidence (test count and the diff-coverage result).
- Running across multiple sessions / worktrees: see
  [`sessions.md`](sessions.en.md). A `Now` entry carries `owner:` and has a handoff
  note in [`active/`](active); claim before starting, hand back when done.

## Now (in progress)

- **Repo-wide review and cleanup** - owner: main (local session, 2026-12-08).
  Review all code and docs; trim meaningless or verbose comments and remove
  duplication. Notes: [`active/review-cleanup.en.md`](active/review-cleanup.en.md).

## Done (recent milestones)

- **Public repository + first CI run** (2026-12-07) - pushed `main` and
  `v0.1.0` to `github.com/danielhongwoo/actree` (public) and added the MIT
  license. The first run failed in 9 Linux/Windows jobs and in CodeQL:
  `src/protocol.cpp` was missing the `<ostream>` include and only compiled on
  macOS libc++ through a transitive include (fixed in `50e6c31`). After the
  fix all 13 CI jobs (including MSVC, ubuntu:20.04, ASan+UBSan, TSan) and
  CodeQL pass. All 37 CodeQL alerts are closed: the 31 code-quality alerts
  in the vendored yyjson by a filter before upload, the 6 in project code by
  reviewed waiver comments in the source (`8146dc1`).
- **Protocol spec v1 + producer** (2026-11-03) - step 1 of the P2 web
  monitor. `protocol.md` to written: per-tick batched messages (`hello` /
  `tree` / `tick` / `halt` / `end`), live stream = JSON Lines log, pre-order
  node index, run lifecycle and exception-tick rules, producer invariants and
  consumer violation handling, observation-only request envelope (`resync`).
  Six spec review rounds (6 personas, 14 reviews) resolved every blocker.
  Additive core.md change: `index()`, `childCount()`/`child(i)`, the
  `category()` contract, `Tree::tickIndex()`, tick index rules, the thread
  contract, `uid()` demoted. Implementation: the core extension + the
  `actree::protocol` producer (`Producer`, `JsonLinesWriter`) + an in-test log
  validator implementing the spec's consumer rules + the `monitor_log`
  example. 283 tests (34 new), 4 code reviews (3 blockers resolved),
  clang-tidy at zero warnings, changed-line coverage leaves only 6 exempt
  lines (unreachable returns, OOM paths). Remaining constraints are recorded
  as design-backlog item 10 (synchronous log sink, no rotation/resume). All
  `.en.md` files re-translated and reviewed separately.
- **CI expansion + packaging** (2026-10-27) - clang-tidy (zero warnings),
  coverage artifact with the PR changed-lines gate, ASan+UBSan, TSan, Release
  builds, clang-format (pinned 23, whole tree reformatted), header
  self-containment, doc link / Korean-English pair checks, Windows MSVC
  (warnings not yet fatal), CodeQL. `cmake --install` and
  `find_package(actree)` / `actree::actree` support; the consumer test checks
  both ways.
- **Docs language policy: Korean authoritative** (2026-10-27) - every doc under
  `docs/` and `docs-for-agent/` is now Korean at the default file name with an
  English `.en.md` translation next to it; the ASCII check, the PostToolUse
  hook, the doc-check skill, CLAUDE.md, the reviewer agents, and all
  cross-links were switched; the 15 English-only docs were translated and
  reviewed. The old `ko/` directories and `.ko.md` files are gone.
- **Unit-test review** - every test checked for a clear intent and necessity
  (`d83b473` fixed 4 vacuous tests, dropped 13 duplicates, named intents;
  `976a3aa` covered the spec rules that had none - ReactiveFallback,
  ForceFailure, KeepRunningUntilFailure had zero tests - 248 tests, each
  group mutation-checked). Behavior the tests pinned but the spec never
  defined was made normative (`96d5b47`, +ko); it surfaced one real bug,
  Switch not resetting its children on a terminal result (`8ae2bb7`, now
  matches BT.CPP).
- **Core wrap-up** - CI (Linux gcc/clang, ubuntu:20.04, macOS), consumer
  CMake options, allocation-free Parallel (`5098e01`). The v0.1.0 tag was
  created on 2026-10-27 once the user judged the core complete (248 tests
  passing).

- **Injectable clock + tick time** - core.md "Time" spec (`8e6297a`) and
  implementation (`e6009ad`): Clock / ManualClock, one read per tick
  accumulated into a non-decreasing tick time, Timeout/Delay on tick time,
  strict numeric port conversion, `examples/clock.cpp`, docs (+ko).

- **Built-in node: TryCatch** - control node for error handling: children
  `0..N-2` are the try body (run in order like a `Sequence`), the last child is
  the catch. All try children succeeding -> `Success` (catch skipped); the first
  try `Failure` skips the later try children, runs the catch in the same tick as
  cleanup, and returns `Failure` regardless of the catch's own result. The catch
  commitment is a run-local latch cleared on a terminal result or `halt()`;
  re-entry restarts at the try body, and `N >= 2` is enforced at build. Spec
  (reviewed; 1 blocker resolved - the same-tick failure->catch handoff; a
  `tree-format.md` JSON-shape entry added), implementation, 14 tests (125 total),
  diff coverage clean (no exempt lines), and a demo in a new `try_catch` example.
- **Built-in node: ParallelAll** - control node that ticks all children to
  completion without halting any early (the predictable sibling of `Parallel`):
  each tick it ticks every not-yet-completed child once and returns `Running`
  until all are terminal, even once enough have failed, then returns `Failure`
  if the number of failed children reaches the failure threshold else `Success`.
  Port `failure_count` (default 1; negative is relative to the child count, read
  as the default when absent/non-integer) is clamped to `[1, child count]`; no
  `success_count`. Spec (reviewed; 2 blockers resolved - port-default and
  threshold-clamp), implementation, 17 tests (111 total), diff coverage clean
  (the lone defensive unreachable `Idle` branch exempt), and a demo in the
  async/parallel example.
- **Built-in node: RunOnce** - decorator that runs its child to completion once,
  then latches that terminal result and replays it for the node's lifetime
  without re-ticking the child. The latch is the node's recorded status, so a
  pre-tick-forced terminal latches the same; `halt()` on a completed `RunOnce` is
  a deliberate no-op (the terminal status survives halt), while an in-progress
  halt resets to Idle and re-runs on re-entry. Spec (reviewed), implementation,
  7 tests (94 total), diff coverage clean (all added include/src lines covered),
  and a demo in the decorators example.
- **Examples suite** - split the single JSON-runner example into standalone
  concept apps under `examples/` (control flow, async/Parallel, reactive,
  decorators, time, blackboard, subtree, programmatic build), covering every
  built-in node family; shared demo leaves in `examples/demo_nodes.h`. Standing
  rule now in CLAUDE.md: a new major feature ships with an example.
- **Built-in node: Delay** - decorator that defers its child: on entry it
  latches `delay_msec` and a start time and returns `Running` without ticking
  the child until the real-time delay elapses, then ticks the child each tick
  (the delay is not re-applied) and returns to Idle on a terminal result so a
  later entry re-waits. An absent/unresolved/non-integer port reads as the
  default 0 (no wait). Implementation + 9 tests (87 total); code-review loop
  (no blockers) (`6947fbf` spec).
- **Built-in node: WhileDoElse** - reactive counterpart of IfThenElse: the
  condition is re-evaluated every tick (not latched), a de-selected running
  branch is halted on a condition flip, and a terminal result (or no-else
  Failure) resets all children incl the condition to Idle. Spec, implementation,
  and 12 tests (78 total); code-review loop (no blockers) (`3ad801a` spec).
- **Built-in nodes: IfThenElse, Switch, SetBlackboard** - spec (reviewed) and
  implementation; a ControlNode child-count range hook; 65 tests (`72b12e2`
  spec).
- **yyjson JSON parser** - replaced the hand-rolled parser with vendored yyjson
  (MIT); dependency policy recorded in `external-libraries.md` (`0ae384b`).
- **Coverage tooling + standard** - `scripts/coverage.sh`, per-change
  `scripts/coverage_diff.sh`, and the coverage note in the review checklist
  (`1acef1a`, `08930a2`).
- **clang-tidy policy + automation** - curated `.clang-tidy` to a clean
  zero-warning library baseline (disables/NOLINTs documented in the coding
  guidelines), a `tests/.clang-tidy` override, and `scripts/lint.sh` /
  `lint_diff.sh` wired into the pre-commit hook and the code loop.
- **Tests split by topic** - `tests/test_*.cpp` + `test_helpers.h` (`adee55c`).
- **Subtree + blackboard scope** - spec (reviewed) and implementation; 38 tests
  (`ab2e3ff` spec, `3e52cb9` impl).
- **Observation and instrumentation hooks** - spec and implementation
  (status-change observer + pre-tick override hook), 45 tests (`90d54b5` spec,
  `892f711` impl).
- **Multi-agent review workflow** - `spec-reviewer` and `code-reviewer`
  subagents plus shared checklists (`233fbb8`, `4afc97b`).
- **BT.CPP v3/v4 comparison** - reference doc (`022b27a`).
- **Blackboard storage = bounded `std::variant` + mutex** (`8973957`).

## Next (queued, ready to start)

- **Built-in nodes: complete.** The queued convenience nodes are all done
  (`RunOnce`, `ParallelAll`, `TryCatch`; `ManualSelector` was dropped as a
  non-goal). No further built-in nodes are planned - the next directions need
  design or a prerequisite (see `Later` below and the roadmap in `prd.md`).

## Later (needs design or a prerequisite)

- See [`design-backlog.md`](../docs/design-backlog.en.md): interactive debugger (1),
  node manifest + static analyzer (2), hot-reload state preservation (3),
  blackboard build-time slot resolution / templated `Blackboard<Types...>` (4),
  flowchart / control-flow view (5).
- Roadmap phases P2 (web monitor) and P3 (remote editing / hot-reload) - see
  [`prd.md`](../docs/requirements/prd.en.md).

## Parking lot (decided-not-now / minor)

- Google-style PascalCase naming is not applied yet (formatting only, not
  naming) - a large rename, deferred.

## Workflow

- Spec authoring and code both use the multi-agent loop (see CLAUDE.md): author
  drafts/implements -> `spec-reviewer` or `code-reviewer` subagent(s) review
  against the shared checklist (blocking gate) -> user approves the spec, then
  the final diff -> commit.

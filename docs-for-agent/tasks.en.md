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

- (nothing in progress)

## Done (recent milestones)

- **Repo-wide review and cleanup + six confirmed bug fixes** (2026-12-08) -
  trimmed meaningless or verbose comments and removed duplication across all
  code and docs (comment/doc cleanup and behavior-preserving refactoring,
  `0c5e311`..`f35e536`). Then fixed the six bugs confirmed by the review
  (`c5783fb` specs, `bad4468` implementation, `5aaeaf6` script): precision
  loss of a real port value, the `unsigned` conversion accepting negative and
  out-of-range values, duplicate JSON keys, the unused `SubTree` builder
  registration, ignored fields, and `format_check.sh` skipping when it could
  not find clang-format. By user decision tree documents are checked strictly
  (an undefined field, a misplaced field, a field of the wrong type, and a
  duplicate key are all errors). Also fixed, found in review: the parser
  recursing without a depth limit, a missing `SubTree` `id` not caught at
  parse time, and string values cut at an embedded NUL. 296 tests (13 new),
  two spec reviews and two code reviews (all blockers resolved), clang-tidy
  with zero warnings, changed-line coverage passes. Left open: the core.md
  Open questions (which notations the numeric conversion accepts, values
  close to zero, the numeric locale) and the Parking lot below.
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
- Earlier milestones (built-in nodes, the clock, subtrees, the
  instrumentation hooks, tooling) are in the git history and `decisions.md`.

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
- Left by the 2026-12-08 review (not fixed):
    - `readFile` checks only the open. Given a directory path it fails with
      `JSON parse error: input length is 0`, which does not name the cause
      (the file cannot be read).
    - Minor suspected items, not checked: the "no hidden allocation" wording
      in the `blackboard.h` class comment, the repeated `run_active_ = false`
      in `protocol.cpp` `emitEndOnError`, the unused `<stdexcept>` in
      `convert.h`, and the unreachable `return Running` in
      ReactiveSequence/ReactiveFallback.
    - Behavior-preserving refactoring candidates: the duplication in
      `control_nodes.h` across Parallel/ParallelAll, the Sequence family,
      ReactiveSequence/ReactiveFallback, and ForceSuccess/ForceFailure (it
      changes the structure of public classes); setValue/get/contains in
      `blackboard.h`, the numeric specializations in `convert.h`,
      registerSimpleAction/Condition in `factory.h`; the llvm tool lookup and
      the coverage build steps repeated across the scripts.

## Workflow

- Spec authoring and code both use the multi-agent loop (see CLAUDE.md): author
  drafts/implements -> `spec-reviewer` or `code-reviewer` subagent(s) review
  against the shared checklist (blocking gate) -> user approves the spec, then
  the final diff -> commit.

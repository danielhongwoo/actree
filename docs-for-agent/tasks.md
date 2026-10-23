# Task board

The actionable to-do list for `actree` - the granular layer below the
[`prd.md`](../docs/prd.md) roadmap. It tracks what is in progress, recently done,
and queued next.

- Big-picture scope lives in [`prd.md`](../docs/prd.md); settled decisions in
  [`decisions.md`](../docs/decisions.md); undecided design in
  [`design-backlog.md`](../docs/design-backlog.md).
- "Done" lists only recent milestones for a quick progress view; the full,
  authoritative record is git history and `decisions.md`. Trim old entries
  rather than letting the list grow without bound.

## Now (in progress)

- **Observation and instrumentation implementation** - building the optional
  status-change observer + pre-tick override hook per core.md (code
  writer/reviewer loop).

## Done (recent milestones)

- **Subtree + blackboard scope** - spec (reviewed) and implementation; 38 tests
  (`8e4821e` spec, `913b2c6` impl).
- **Observation and instrumentation hooks** - spec only, not yet implemented
  (`1852260`).
- **Multi-agent review workflow** - `spec-reviewer` and `code-reviewer`
  subagents plus shared checklists (`abb5a70`, `09c3ffa`).
- **BT.CPP v3/v4 comparison** - reference doc (`6425ac6`).
- **Blackboard storage = bounded `std::variant` + mutex** (`dce6e33`).

## Next (queued, ready to start)

- **Observation and instrumentation implementation**: the spec is written
  (core.md "Observation and instrumentation") but not implemented. Build the
  optional status-change observer + pre-tick override hook (observer interfaces,
  zero cost when unused). Foundation for the monitor, record/replay, debugger,
  and fault injection. Finalize the interface signatures first.
- **Quick builtin nodes**: `SetBlackboard`, `IfThenElse`, `Switch` - small and
  self-contained (one node + tests each). Good incremental wins.
- **clang-tidy google-* fix**: `NOLINT(google-explicit-constructor)` on the
  `Result(T)` ctor + a `tests/.clang-tidy` (and `examples/.clang-tidy`) that
  disables `google-build-using-namespace`. Config-correctness for CI
  (clang-tidy is not installed locally).

## Later (needs design or a prerequisite)

- See [`design-backlog.md`](../docs/design-backlog.md): interactive debugger (1),
  node manifest + static analyzer (2), hot-reload state preservation (3),
  blackboard build-time slot resolution / templated `Blackboard<Types...>` (4),
  flowchart / control-flow view (5).
- Roadmap phases P2 (web monitor) and P3 (remote editing / hot-reload) - see
  [`prd.md`](../docs/prd.md).

## Parking lot (decided-not-now / minor)

- Google-style PascalCase naming is not applied yet (formatting only, not
  naming) - a large rename, deferred.
- `features.md` intentionally has no Status marker; whether to drop the Status
  markers in the other docs is an open style question, not scheduled.

## Workflow

- Spec authoring and code both use the multi-agent loop (see CLAUDE.md): author
  drafts/implements -> `spec-reviewer` or `code-reviewer` subagent(s) review
  against the shared checklist (blocking gate) -> user approves the spec, then
  the final diff -> commit.

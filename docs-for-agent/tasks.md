# Task board

The actionable to-do list for `actree` - the granular layer below the
[`prd.md`](../docs/prd.md) roadmap. It tracks only concrete, current work and
what is queued next.

- Big-picture scope lives in [`prd.md`](../docs/prd.md); settled decisions in
  [`decisions.md`](../docs/decisions.md); undecided design in
  [`design-backlog.md`](../docs/design-backlog.md).
- Completed work is recorded by git history and `decisions.md`, so it is not
  duplicated here. When a task is done, delete it (do not keep a "done" pile).

## Now (in progress)

- **Subtree + Scope implementation**: the spec is reviewed and approved
  (core.md Scope + Subtrees; tree-format.md Subtrees). Implement: `Blackboard`
  parent/scope + remap table; `getInput`/`setOutput` chain resolution; factory
  named-tree (`trees`) parsing + a `SubTree` node + static expansion with
  unknown-name / cycle / depth build errors; the `SubTree` node class; tests.
  The final diff goes to the user before commit (code writer/reviewer loop).

## Workflow

- Spec authoring uses the multi-agent loop (see CLAUDE.md "Multi-agent spec
  authoring"): author drafts -> `spec-reviewer` subagent(s) review against
  `spec-review-checklist.md` (blocking gate) -> user approves spec -> implement
  -> user approves final diff -> commit.

## Next (queued, ready to start)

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

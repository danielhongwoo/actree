# Delay built-in node

owner: main session
status: implementing

## Resume point

Spec is approved by the user and committed (`docs/spec/core.md`, Decorator nodes,
after `Timeout`). Port name confirmed as `delay_msec`. Next action: **implement
`DelayNode`** and run it through the code-review loop. Nothing implemented yet.

Spec-review history: first round (3 lens groups A/B, C/E, D/F) raised one blocker
(core.md non-goals still listed Delay - fixed) plus testability minors, all
folded into the bullet - entry defined by `Idle` status, waiting-tick return
value stated, clock origin + `delay_msec` fixed at entry, `>= delay_msec`
predicate, delay<=0 and unresolved-port handling, reactive-parent re-entry
restarts the full delay, halt across states, "wall-clock" -> "elapsed real time".
Re-review passed clean (no new issues).

## Decisions / context

`Delay` is the mirror of `Timeout`: a decorator (1 child) that defers ticking
its child. Reference: BT.CPP v4 `DelayNode`.

- Behavior: on entry, start a timer and return `Running` without ticking the
  child until `delay_msec` wall-clock ms elapse; then tick the child every tick
  and return its status (delay not re-applied while it runs); on the child's
  terminal status, return it and reset the timer so a later re-entry waits
  again. `delay_msec <= 0` (default 0) means no wait. `halt()` resets the timer
  and halts the child.
- Port name: chose `delay_msec` (BT.CPP-standard, self-documenting). `Timeout`
  uses `msec`; flagged this minor inconsistency to the user at the approval
  checkpoint - switch to `msec` if they prefer internal consistency.
- Implementer note: the spec says an absent/unresolved/non-integer `delay_msec`
  reads as the default (0 = no wait). This intentionally differs from
  `TimeoutNode`, which keeps the last member value when `getInput` returns
  nullopt. Do NOT copy that quirk - reset to the default on an unresolved value.
  Also read `delay_msec` once at entry and latch it for the wait (do not re-read
  it every tick the way `TimeoutNode` re-reads `msec`).
- tree-format.md: deliberately NOT changed. `Delay` is shape-identical to
  `Timeout` (a decorator with one ordinary port); the "Built-in node ports"
  section only fixes nodes with special child-count/port shapes, and `Timeout`
  has no entry there either. Adding one for `Delay` would be inconsistent.
- comparison-btcpp.md: NOT changed (its `actree` column already lags - lists
  implemented IfThenElse/Switch as "roadmap"; the doc is explicitly allowed to
  drift, and the WhileDoElse change did not touch it).

## Feasibility (confirmed, one constraint recorded)

Mechanism is proven - identical to `Timeout` (int ms port, wall-clock deadline
latched across ticks, reset on halt). One constraint surfaced: `Timeout` is
currently untested and the repo has no pattern for deterministic time-based
tests. Recorded as a design-backlog item ("Injectable time source for
time-based nodes"). Does not change the `Delay` spec (behavior is wall-clock
regardless); it is decided at implementation time (short real sleeps vs an
injectable clock).

## Next steps

1. Spec-review loop: spawn `spec-reviewer` against
   `docs-for-agent/spec-review-checklist.md`, once per lens in parallel.
2. Resolve every blocker (blocking gate); re-review after non-trivial changes.
3. User approves the spec.
4. Implement `DelayNode` in `include/actree/decorator_nodes.h` (mirror
   `TimeoutNode`), register `"Delay"` in `src/factory.cpp`, add tests, then the
   code-review loop -> lint/coverage once -> user approves diff -> commit.

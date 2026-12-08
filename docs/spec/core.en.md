# spec: core (execution engine)

*This is the English translation of the Korean original [core.md](core.md). On any divergence the Korean wins.*

<!-- status: written -->

## Purpose

The normative spec of the engine that builds and runs behavior trees. It defines
status, the node model, built-in node behavior, and the contracts and invariants
of data flow.

## Scope and non-goals

- **Scope**: status, the node model and lifecycle, the return rules of built-in
  nodes, blackboard/port and blackboard scope, subtrees, the time source,
  factory (with multi-document `include` composition), tree execution.
- **Non-goals**: scripting/pre-post-conditions, the SKIPPED status,
  logging/visualization, and further convenience nodes not yet specified
  (`ManualSelector`, etc.); for time: wall-clock or calendar time, per-node or
  per-subtree clocks, time advancing within a tick, and the tree scheduling its
  own wake-ups (sleeping until a deadline). The node manifest
  and the concrete subtree representation (JSON) are covered in
  [tree-format.en.md](tree-format.en.md).

## status

```cpp
enum class Status { Idle, Running, Success, Failure };
```

- status is **the value a node returns when ticked**. `Success`/`Failure` are
  terminal; `Running` means in progress (continue on the next tick).
- `Idle` is the initial/reset state and is **not used as a return value**: if
  `tick()` returns `Idle`, `executeTick()` throws a `LogicError` (a contract
  violation).
- A parent decides its own behavior from the child's return value. The root's
  return value is the tree's result for that tick.

## Node model

- Every node inherits from `TreeNode`. Core interface:
  - `Status executeTick()`: calls `tick()` and records the result as status
    (the only public execution path).
  - `virtual Status tick()` (protected, pure virtual): each node's actual
    behavior.
  - `virtual void halt()`: resets the node to `Idle` from any status - `Running`
    or a retained terminal result - and halts every descendant that is not
    `Idle`; a no-op on a node that is already `Idle`. This is the general halt
    contract the built-in rules below refer to. (A node MAY retain a latched
    terminal result across `halt()` where its own rule says so; `RunOnce` is the
    one built-in that does, staying at its terminal status instead of
    resetting - see its rule below.)
  - `status()`, `name()`, `uid()`, `index()`, `category() -> NodeCategory`,
    `registrationId()`, `config()`. `config()` exposes the node's configured
    port map (port name -> the string held in `NodeDef` as is; a literal or a
    blackboard reference `{key}`; the rule that turns a JSON literal into a
    string belongs to [tree-format.en.md](tree-format.en.md)) and the
    blackboard scope the node belongs to. The port map of a `SubTree` node is
    empty (boundary remapping is a binding of the child scope, not a port - see
    Subtrees).
  - `childCount() -> size_t`, `child(i) const -> const TreeNode*` (read-only
    structure traversal; see "Node index and structure traversal" below).
  - `getInput<T>(key) -> std::optional<T>`, `setOutput<T>(key, value) -> bool`.
  - `tickTime() -> std::chrono::nanoseconds`: the current tick time (see
    "Time").
- **Category (`NodeCategory`) and child-count invariants** (enforced at tree
  creation):
  - `Leaf`: 0 children.
  - `Control`: 1 or more children.
  - `Decorator`: exactly 1 child.
- Children are owned by `Tree` via `unique_ptr`, and control/decorator nodes
  point at them with non-owning raw pointers.
- **Node index and structure traversal.** Each node of a tree receives a **node
  index** `index()` at build time: an integer numbered from 0 in pre-order of
  the fully expanded node graph (after subtree expansion), with the root at 0.
  A `SubTree` node itself receives an index, and the root of its body is the
  `SubTree`'s index + 1. A parent's index is always less than its children's
  indices, siblings get increasing indices in declaration order, and the
  descendants of a node form a contiguous range right after that node. The
  index is determined only by the pre-order of the **expanded node graph** (the
  root definition with each `SubTree` replaced by the tree it references;
  independent of node names, port values, and unreferenced named trees). So two
  builds with the same expanded graph MUST get the same index assignment
  regardless of build path (`*FromJson`, `*FromFile`, `*FromDefinition` with
  `NodeDef`/`TreeSet`), process, or rebuild (a change to the assignment rule is
  a contract change - see versioning in [protocol.en.md](protocol.en.md)) - that
  is why logs, monitors, and replay refer to nodes by index. The index is
  stable only while the expanded graph is the same: a structural edit of the
  definition shifts the indices after the edit point, and matching nodes before
  and after an edit is not covered here
  ([../design-backlog.en.md](../design-backlog.en.md) item 3). The `index()` of a
  node that belongs to no tree is 0 (meaningless). `uid()` is a process-local
  diagnostic identifier and does not guarantee uniqueness within a tree or
  stability across processes or rebuilds; `index()` SHOULD be used to identify
  nodes. A node exposes its children through `childCount()` / `child(i)`: a Leaf
  node has 0, `i` is the child order (= index order), and an out-of-range `i`
  MUST return `nullptr`. `index()`, `category()`, `childCount()`, and `child(i)`
  MUST NOT allocate and MUST NOT throw; being a read-only traversal that returns
  const nodes, they can be used by observers and hosts to enumerate the tree
  structure (for the thread conditions see the tree thread rule in "Time").
  `Tree::nodes()` holds all nodes, and the `index()` of `nodes()[i]` MUST be
  `i`. Changing the tree's structure (the node set, the child lists, the root)
  after the build is a contract violation.

### Leaf node bases

- `ActionNode` (synchronous/asynchronous, may return `Running`), `ConditionNode`
  (always `Success`/`Failure`).
- `StatefulActionNode`: the async standard. `onStart()` from Idle, `onRunning()`
  from Running, `onHalted()` on halt while Running. Neither may return `Idle`.
- `SimpleActionNode`/`SimpleConditionNode`: `std::function<Status(TreeNode&)>`
  wrappers.
- `ThreadedActionNode`: an opt-in action for a genuinely blocking call that
  cannot be chunked into ticks. See "Threaded actions" below.

### Threaded actions (ThreadedActionNode)

The default async model is tick-based (`StatefulActionNode`) and the engine core
is single-threaded. `ThreadedActionNode` is an **opt-in** exception for work that
is **blocking and cannot be split across ticks** (a blocking syscall, a slow
synchronous library call). It runs that work on a worker thread while the tick
loop keeps running and polls for completion.

Contract (normative):

- **Blackboard access stays on the tick thread**: the worker must not touch the
  blackboard. Inputs are snapshotted on the tick thread when the work starts, and
  the result is written to the blackboard on the tick thread when the work
  completes. (The blackboard is also internally synchronized, but this contract
  keeps worker/tick data flow explicit rather than relying on that.)
- **Time stays on the tick thread**: the worker must not call `tickTime()` or
  read the tree's clock (see "Time"); it uses a value captured on the tick
  thread with the input snapshot.
- **Large data via a side channel**: the blackboard carries small control data;
  bulk data is passed to/from the worker through a user-owned side channel (for
  example a `shared_ptr` to an immutable snapshot), whose thread-safety is the
  user's responsibility.
- **Halt is cooperative**: `halt()` signals cancellation and then joins the
  worker; a thread cannot be forcibly killed. If the blocking call cannot be
  cancelled, `halt()` blocks until the worker returns - so a `ThreadedActionNode`
  must only wrap work that can be cancelled or bounded. Tree halt, hot-reload,
  and shutdown must join running workers first.
- **Exceptions**: an exception must not escape the worker thread (that would call
  `std::terminate`); the worker catches it and reports `Status::Failure`.
- **Result latency**: completion becomes visible to the tree on the next tick
  (when the node is polled), not at the instant the worker finishes.
- **Lifecycle hooks and thread affinity**: `onStart()` runs on the tick thread
  on the tick that launches the worker, before `work()` starts; `work()` runs on
  the worker thread; `onComplete(result)` runs on the tick thread, on the tick
  that observes completion, after `work()` has returned and with its result
  (`Failure` if `work()` threw or returned `Idle`). An activation ended by
  `halt()` never reaches `onComplete()`; its result is discarded. Input ports
  MUST be read in `onStart()` and output ports MUST be written in
  `onComplete()` - the only hooks on the tick thread; `work()` MUST NOT touch
  ports (see the blackboard rule above).
- **Terminal result is retained until halt**: once complete, the node keeps its
  terminal status and does not relaunch the worker on later ticks; `halt()`
  resets it to `Idle`, after which the next tick starts a fresh activation.

Caveats: the worker operates on the input snapshot and does not see blackboard
changes made while it runs (no mid-flight reactivity); each activation uses a
thread (prefer a bounded thread pool); a subtree using threaded actions is no
longer deterministic in timing. Use `StatefulActionNode` whenever the work can
be chunked into ticks.

## Built-in node return rules (normative)

Control nodes. Unless its rule says otherwise, a Control node resets all of its
children to `Idle` on the tick it returns a terminal status, so a child that
retains a terminal result (a `ThreadedActionNode`, for example) does not replay
it on the parent's next entry. One built-in says otherwise: `SequenceWithMemory`
on `Failure` leaves the already-succeeded children at `Success` (that is its
remembered progress).

- `Sequence`: tick from the front. On a child `Failure`, immediately `Failure`
  (reset progress). If all `Success`, `Success`. Remembers the `Running`
  position.
- `SequenceWithMemory`: same, but does not reset progress on `Failure`: the
  failed child and those after it are halted, the children before it keep their
  `Success` status, and the next tick resumes from the failed child. On
  `Success` all children are reset like a `Sequence`.
- `Fallback`: on a child `Success`, immediately `Success`. If all `Failure`,
  `Failure`. Remembers the `Running` position.
- `ReactiveSequence` / `ReactiveFallback`: re-evaluate from the start every
  tick. On every tick that returns `Running`, every child other than the
  `Running` one is halted (so a child that was `Running` on the previous tick
  and is no longer selected is halted on the tick that de-selects it); on a
  terminal result all children are reset.
- `Parallel`: tick all children in one tick. `Success` if success count >=
  success threshold; `Failure` if failure count >= failure threshold (or the
  success threshold can no longer be met); otherwise `Running`. Threshold ports:
  `success_count` (default -1 = all), `failure_count` (default 1). A negative
  value is relative to the child count. A `success_count` greater than the child
  count can never be met and is a contract violation (a `LogicError` when
  ticked).
- `ParallelAll`: evaluates **all** of its children (it does not short-circuit on
  the first child to resolve, the way `Sequence`/`Fallback` do), but unlike
  `Parallel` it ticks each child **at most once per round** (a round is one
  entry-to-verdict span: from all children `Idle` to the tick that produces a
  verdict and resets them) and **never halts a child early to return a
  verdict** - it runs every child to completion first, then decides. Each tick,
  tick every not-yet-completed child once; a child that has reached a terminal
  status is not ticked again and its result is remembered
  for the rest of the round. While any child is still `Running`, return
  `Running` - even once enough children have already failed to meet the
  threshold. The verdict is produced on the tick on which the **last** child
  reaches a terminal status (so an all-synchronous `ParallelAll` decides on its
  first tick): it resets all children to `Idle` (so a later entry re-runs them all) and returns
  `Failure` if the number of failed children >= the failure threshold, otherwise
  `Success`. Threshold port: `failure_count` (default 1; an absent, unresolved,
  or non-integer value reads as the default). A negative value counts relative to
  the child count - it resolves to `child count + 1 + value`, so `-1` means all
  children must fail and `-2` all but one (mirroring `-1` = "all" for
  `success_count` in `Parallel`). Because `ParallelAll` always produces a verdict
  at round end, the effective threshold is then clamped to between 1 and the
  child count inclusive so that both outcomes stay reachable: the low end fails
  on any single child failure, the high end only when every child fails. There is
  no `success_count`. `ParallelAll` takes 1 or more children (the generic
  control-node range); a single-child `ParallelAll` relays that child's terminal
  result. `halt()` is the normal control-node halt (halt any `Running` children,
  reset to `Idle`).
- `IfThenElse`: **2 or 3 children**. Child 0 is the condition (any node; its
  `Success`/`Failure` selects the branch, `Running` defers the decision), child 1
  the `then` branch, child 2 the optional `else` branch. Tick child 0 first;
  while it is `Running`, return `Running`. On child 0 `Success` run the `then`
  branch, on `Failure` run the `else` branch (or return `Failure` immediately
  when there is no `else`). The chosen branch is **latched**: while it is latched
  child 0 is not ticked again, and a `Running` branch keeps returning `Running`
  across ticks. When the branch reaches `Success`/`Failure` the node returns that
  status and resets - it halts the branch child and clears the latch, so the next
  tick re-evaluates child 0 from `Idle`. Not reactive. `halt()` halts whichever
  child is `Running` and clears the latch.
- `WhileDoElse`: **2 or 3 children**, the **reactive** counterpart of
  `IfThenElse`. Child 0 is the condition (any node), child 1 the `do` branch,
  child 2 the optional `else` branch. The condition is **re-evaluated every
  tick** - unlike `IfThenElse` it is not latched, so child 0 is ticked first on
  every tick even while a branch is `Running`. While child 0 is `Running`,
  return `Running`. Otherwise child 0 `Success` selects the `do` branch and
  `Failure` selects the `else` branch, or selects no branch when there is no
  `else`. A branch other than the selected one that was left `Running` by a
  previous tick is halted this tick - so when the condition flips the previously
  running branch stops, including a `Running` `do` branch in the 2-child form
  when the condition flips to `Failure`. The selected branch (if any) is then
  ticked and the node returns its status; a `Running` selected branch returns
  `Running` (child 0 is still re-evaluated next tick). When the selected branch
  returns a terminal status, or when `Failure` selects no branch, the node
  resets all children to `Idle` (child 0 included, so the next tick re-ticks the
  condition from `Idle`) and returns that status (`Failure` in the no-else
  case). `halt()` halts whichever children are `Running` and resets to `Idle`.
- `Switch`: **2 or more children** - `N` case branches (`N >= 1`) followed by
  exactly one default branch, so `children = N + 1` (a default-only `Switch` is
  not allowed). Port `variable` holds the value to match, read as a string; ports
  `case_1 .. case_N` hold the string case values for children `0 .. N-1`; the
  last child is always the default. Each tick, read `variable` and select the
  first child (lowest index) whose `case_i` equals it by string comparison, or
  the default child if none match. A `variable` that resolves to no value (absent
  key, or a stored value not retrievable as a string) selects the default; a
  missing or empty `case_i` port simply never matches a non-empty `variable`.
  `Switch` holds no latch: every tick re-reads `variable` and re-selects,
  including after the selected child returned a terminal status. **Reactive to
  the variable**: if no child is currently `Running` (first tick, or after a
  terminal result) the selected child is ticked directly; if the selection
  changes while a child is `Running`, that running child is halted before the new
  selection is ticked. Return the selected child's status; on a terminal result
  all children are reset to `Idle` (the general Control-node rule), so a child
  that retains its result runs again from its start when re-selected. `halt()`
  halts the currently `Running` child (if any) and resets to `Idle`.
- `TryCatch`: **2 or more children** - children `0 .. N-2` are the **try** body
  and the last child (`N-1`) is the **catch** (a 2-child `TryCatch` is one try
  child and one catch). Run the try body in order like a `Sequence` (tick from
  the front; a `Running` try child is remembered and resumed next tick; each
  `Success` advances to the next try child), with one difference: a try `Failure`
  does not reset progress the way a bare `Sequence` would - it routes to the
  catch. If every try child succeeds, return `Success` and never tick the catch.
  On the tick a try child returns `Failure` (including a try child that was
  `Running` and then fails - that is its first failure, and it does not advance),
  switch to the catch: the later try children are not ticked, and the node ticks
  the catch child in that **same tick** (as a `Sequence` advances within one
  tick). If the catch resolves synchronously the node returns `Failure` on that
  tick; otherwise it returns `Running` and resumes the catch on later ticks. Once
  the catch reaches a terminal status (`Success` or `Failure`), return `Failure`
  **regardless of the catch's own result** - the catch is cleanup, not a recovery
  path, so a catch `Success` does not make the node `Success`. The catch phase is
  **latched** (run-local): while it is latched the try body is not ticked again.
  On a terminal result (the all-succeeded `Success` or the post-catch `Failure`)
  the node resets all children to `Idle` and clears the catch latch, so a later
  entry restarts from the try body. Not reactive: a `Running` try child is
  awaited, not re-evaluated. `halt()` halts whichever child is `Running` (a try
  child or the catch), resets to `Idle`, and clears the catch latch.

Decorator nodes:

- `Inverter`: `Success` <-> `Failure`, `Running` passes through.
- `ForceSuccess`/`ForceFailure`: `Running` if the child is `Running`, otherwise
  `Success`/`Failure` respectively.
- `KeepRunningUntilFailure`: `Running` while the child keeps succeeding,
  `Failure` on failure. The child is reset to `Idle` after each `Success` (so it
  runs again from its start on the next tick) and on the terminating `Failure`;
  a `Running` child passes through as `Running`. `halt()` halts the child
  unless it is `Idle`.
- `RunOnce` (no ports): runs its child to completion once, then latches that
  result and replays it for the rest of the node's lifetime. On the entry tick
  (any tick taken while the node is `Idle` with nothing latched: the first tick,
  or the first tick after an in-progress `halt()` reset described below) and
  every later tick until the child completes, the node ticks the child and
  returns `Running` while the child is `Running`. When the node first records a
  terminal status - normally because the child returned `Success` or `Failure`
  (a terminal result forced through the pre-tick hook counts the same) - it
  latches that status and is considered completed. Once completed, every
  `executeTick()` records (and `status()` reports) the latched terminal status
  and the child is NOT ticked again; the node never returns to `Idle` or
  `Running` thereafter. The latch is retained for the node's lifetime and is NOT
  cleared by `halt()`: a `halt()` on a completed `RunOnce` is a no-op - the
  recorded status stays at the latched terminal value, so it causes no status
  change and no observer notification - and a reactive parent that halts and
  later re-selects a completed `RunOnce` still gets the latched result without
  the child running again. This is a deliberate, node-specific exception to the
  general rule that `halt()` resets a node to `Idle` (see the Node model). By
  contrast, a `halt()` taken while the first run is still in progress - the child
  is `Running` and nothing has been latched yet - halts the child and resets the
  node to `Idle` (the normal halt), so a later entry starts the run over. (actree
  has no `SKIPPED` status, so a completed `RunOnce` replays the child's actual
  result rather than reporting a skip.)
- `Repeat` (port `num_cycles`, default 1, -1 = infinite): repeat until the child
  succeeds the given number of times. Immediately `Failure` on a child failure.
  The child is reset to `Idle` between cycles. A `Running` child makes the node
  `Running` without counting a cycle; the cycle continues on the next tick.
  Cycles completed so far are forgotten on `halt()` and on the node's own
  terminal result, so every entry starts from zero.
- `RetryUntilSuccessful` (port `num_attempts`, default 1, -1 = infinite): retry
  on a child failure. `Success` on success, `Failure` when exhausted. The child
  is reset to `Idle` between attempts. A `Running` child makes the node
  `Running` without consuming an attempt; the attempt continues on the next
  tick. Attempts used so far are forgotten on `halt()` and on the node's own
  terminal result, so every entry starts from zero.
- `Timeout` and `Delay` share these terms. A **run** starts on a real tick of
  the node (not a forced result) while no run is in progress. On that entry tick
  the node reads its port as an `int` number of milliseconds - an absent,
  non-integer, negative, or out-of-range value reads as 0 - and takes the
  current tick time (see "Time") as the run's start; both are fixed for the run.
  **Elapsed** time is the current tick time minus the start, compared at full
  precision against the port value. A run ends when the node returns a terminal
  status or is halted. A terminal child result is relayed without resetting the
  child, so a child that retains its result (a `ThreadedActionNode`) replays it
  on the next run until halted. `halt()` halts the child unless it is `Idle` (so
  a child holding a terminal result is reset too), ends any run in progress, and
  resets the node to `Idle`. A result forced on the node itself by the pre-tick
  hook neither starts nor ends a run.
- `Timeout` (port `msec`, default 0): a Decorator node that bounds how long its
  child may run. On every tick of a run, entry included, it first compares: if
  elapsed is at least `msec`, it halts the child (if `Running`), returns
  `Failure`, and ends the run without ticking the child; otherwise it ticks the
  child and returns the child's status. A `msec` of 0 therefore fails on the
  entry tick. The limit is checked only when the node is ticked, so its
  precision depends on how often the tree is ticked.
- `Delay` (port `delay_msec`, default 0): a Decorator node that defers its child.
  While elapsed is less than `delay_msec` it returns `Running` without ticking
  the child; from the first tick where elapsed reaches `delay_msec` it ticks the
  child and returns the child's status, and while the child stays `Running` it
  keeps ticking it (the delay is not re-applied within the run). A `delay_msec`
  of 0 ticks the child from the entry tick. Elapsed time is not carried across
  runs, so a reactive parent that halts and later re-selects the node makes it
  wait the full delay again.

Action nodes:

- `SetBlackboard` (ports `output_key`, `value`): writes into the blackboard
  entry named by `output_key`, then returns `Success`. `output_key` is a literal
  key name (not a `{ref}`), resolved and written in the node's own scope, so a
  boundary binding on that key is honored. `value` is either a literal, stored as
  a string, or a `{src}` reference: the current value of `src` is copied as the
  stored `BlackboardValue` unchanged (so the alternative is preserved - except
  that a `src` resolved across a boundary to a literal binding reads as a string,
  and is copied as such). `SetBlackboard` returns `Failure` if the copy source
  `{src}` has no value (nothing to copy) or if the write is rejected (for example
  `output_key` resolves to a read-only literal-bound key); a literal `value`
  written to a writable key always succeeds. A missing `output_key` or `value`
  port is a misconfiguration and returns `Failure`. A Leaf node (no children).

Child-count rules. Beyond the generic category rule (Leaf 0, Decorator 1,
Control >= 1), a built-in node type MAY declare a stricter child-count range
(`IfThenElse` = 2 or 3; `WhileDoElse` = 2 or 3; `Switch` >= 2; `TryCatch` >= 2).
The build MUST
validate the attached child count against that range as part of the same
build-time structural check, returning an error `Result` on violation.

## blackboard and port

- `Blackboard`: string key -> `BlackboardValue` storage, where `BlackboardValue`
  is a bounded `std::variant` over the fixed built-in value types (the types
  `convertFromString` supports). No `std::any`, so no RTTI and no hidden
  allocation. The store is internally synchronized (mutex) and `get` returns a
  value by copy, so it is safe to access from more than one thread. Each
  blackboard optionally has a **parent scope** (see Scope below). `set<T>`
  (`T` must be a `BlackboardValue` alternative) / `setValue` / `get` /
  `contains` / `clear`. `set`/`setValue` return `false` when a write is rejected
  (for example a key bound to a read-only literal). `clear` removes only the
  local scope's private entries; it does not follow bound keys into parent
  scopes.
- A port value is either a **literal** or a **blackboard pointer `{key}`**.
  `getInput<T>` parses a literal via `convertFromString<T>`, and for `{key}`
  looks it up in the node's scope (as-is if stored as T, converted if a string).
- `convertFromString<T>` built-in support: string, int, long, unsigned, unsigned
  long, float, double, bool. Extend to custom types with a specialization. When
  a conversion fails, `getInput` MUST return an empty `std::optional`.
- A conversion to a numeric type (int, long, unsigned, unsigned long, float,
  double) must fail when it is given a value `T` cannot hold, and MUST NOT
  succeed with a different value that was truncated or wrapped around. (A
  float/double rounding to the nearest representable value is not such a case.)
  The following values MUST fail to convert:
  - The empty string, and a value with other characters after the number
    (`50ms`).
  - For an integer type (int, long, unsigned, unsigned long), a value with a
    fraction or an exponent (`3.0`, `1e3`) and any other value containing a
    character that is not a decimal digit (`0x10`, `inf`). A sign and
    whitespace before the number are covered separately below.
  - A value beyond the range of `T`: for an integer type, a value greater than
    the maximum or less than the minimum (`4294967296` for `unsigned`, and so
    on); for float/double, a value that becomes infinity when converted to `T`
    (`1e999`). The range is that of the platform's `T`.
  - For an unsigned type (unsigned, unsigned long), a value with a `-` sign
    (`-1`, `-0`).

  For a numeric type `T`, a value written in the JSON number grammar (a number
  port value of tree-format.md is kept in this form) MUST be accepted unless it
  matches a failure condition above or an unsettled case below. The following
  is not settled (Open questions):
  - Whether notations outside the JSON number grammar are accepted: whitespace
    before the number, a `+` sign, leading zeros (`007`), and for float/double
    hexadecimal notation, `inf`/`nan`, and a decimal point without digits
    (`1.`, `.5`).
  - How a value too close to zero to be represented as a normal float/double
    value (`1e-400`, and so on) is handled.
  - The behavior when the host process's numeric locale (`LC_NUMERIC`) is not
    "C". The rules above assume the "C" locale.

  A tree document MUST NOT depend on behavior that is not settled.

### Scope

A blackboard is not a single global but a per-**scope** unit. Like a function's
local variables, a subtree has its own scope and exchanges data with the outside
only through the keys it explicitly remaps at its boundary.

- A tree has a single **root scope**. Each subtree instance introduces one
  **child scope**, so scopes form a **chain**: child -> parent -> ... -> root.
  The scope a node belongs to is fixed at tree build and does not change while
  the tree runs.
- **Resolution.** A node's port reference `{key}` MUST be resolved against the
  scope the node belongs to:
  - if `key` is a **bound key** (remapped at this scope's boundary to a key in
    the parent scope), the access is redirected to the bound key in the parent
    scope, recursively up the chain;
  - otherwise `key` is a **private key** local to this scope.

  Resolution walks the chain to a single target scope and key. If that target
  holds no value, a read returns an empty `std::optional` exactly like a missing
  private key: a bound-but-unset key is "absent", not an error.
- **Binding is bidirectional.** A boundary remapping binds a child-scope key to
  one parent-scope key for both reads (`getInput`) and writes (`setOutput`):
  reading a bound key reads the parent's value, writing a bound key writes the
  parent's value. A boundary entry may instead bind a child key to a **literal**
  rather than a parent key: it is read-only input, resolved like a port literal
  (the stored string is converted per the reading node's `T` via
  `convertFromString`, so it never participates in the exact-type blackboard
  match), and a `setOutput` to it does not propagate outward and returns `false`.
- **Synchronization across scopes.** Resolving a `{key}` across the chain locks
  each scope's blackboard independently, one hop at a time; there is no
  cross-scope atomicity (a multi-hop read or write is not one atomic operation).
  This preserves the per-blackboard guarantee without introducing a global lock.
- **Isolation by default.** A key that is not listed at the boundary is private:
  it exists only in that scope and is invisible to the parent and to sibling
  subtrees. Only remapped keys cross the boundary, like function parameters.
- A tree without subtrees has only the root scope, and all nodes share it,
  behaving identically to a single flat blackboard.
- The **declaration syntax** for boundary remapping (child key <-> parent key or
  literal) and the subtree representation are a contract defined in
  [tree-format.en.md](tree-format.en.md).

## Subtrees

A **subtree** lets a named tree be reused inside another tree. A `SubTree` node
references a tree by name; at tree build it is expanded so the referenced tree's
root becomes the subtree's body, and a fresh **child scope** (see Scope) is
created for that body.

Normative behavior:

- **Category and structure.** A `SubTree` is a **Decorator**-category node: its
  single child is the referenced tree's root, supplied by expansion rather than
  by a `children` array (a `SubTree` MUST NOT declare `children`). The
  category/child-count invariant is checked against the expanded body (exactly
  one child), and the referenced tree's own nodes are validated at build like
  any other nodes - so an unknown, empty, or otherwise ill-formed referenced
  tree makes creation fail with an error `Result`.
- **Passthrough semantics.** A `SubTree` holds no status of its own beyond
  mirroring its body: ticking it ticks the body and returns the body's status
  unchanged, adding no latch. Re-ticking a `SubTree` whose body returned a
  terminal status does whatever the body does (the body governs its own
  re-entry). `halt()` follows the general halt contract (see Node model): it
  halts the body unless the body is `Idle` - a body holding a terminal result is
  reset too - and resets the `SubTree` to `Idle`; it is a no-op only when the
  `SubTree` itself is `Idle`.
- **Scope creation.** Each `SubTree` instance creates one child scope whose
  parent is the scope the `SubTree` node belongs to. Two instances of the same
  named tree get two independent scopes. Keys are resolved per the Scope rules;
  only keys remapped at the `SubTree` boundary cross into the parent scope.
- **Static expansion and recursion.** Expansion happens at tree build, not at
  tick time. A subtree reference that cannot be resolved (unknown tree name), or
  that forms a cycle (a tree reaching itself directly or transitively), MUST make
  tree creation fail with an error `Result`. The engine never expands or recurses
  into subtrees at tick time; the built tree is a finite node graph.
- **Depth bound.** The tree has a bounded maximum depth. Because expansion
  inlines each referenced tree, the depth limit MUST be enforced against the
  **fully expanded** node graph (the depth tick-time traversal actually
  descends), not the source nesting; exceeding it is a build-time error `Result`
  of the same class as the cycle/unknown-name errors. When document text is
  read, the same limit, counted the same way, MUST also be applied to the
  source nesting within one tree: a document nested deeper than that is an
  error `Result` even when that tree is not built. So a very deeply nested
  document cannot exhaust the reader's resources.
- **Lifetime.** A `SubTree`'s body and child scope are created when the tree is
  built and live for the tree's lifetime; nothing about a subtree is created or
  expanded on the tick path.

The concrete JSON representation (how trees are named, how a `SubTree` node and
its boundary remapping are written) is a contract defined in
[tree-format.en.md](tree-format.en.md).

## Time

Time-based behavior (`Timeout`, `Delay`) reads time from a **clock** held by the
tree instead of the system clock, so tests, simulation, and replay can control
time instead of sleeping, while the default keeps real-time behavior. User nodes
that measure elapsed time SHOULD use `tickTime()`; decisions made from other
time sources (the system clock read directly, a `ThreadedActionNode` worker's
completion time) are not reproduced by replay.

Normative behavior:

- **Clock.** An abstract interface (virtual dispatch, like the instrumentation
  taps) with one operation, `now() noexcept`, returning a
  `std::chrono::nanoseconds` reading from an arbitrary origin. Only differences
  between successive readings of one clock are used. Reading MUST NOT throw and
  SHOULD NOT allocate. A reading lower than the previous one (a simulator reset,
  a looping log) is allowed and is not an error.
- **Default and ManualClock.** Without a supplied clock the tree uses the
  platform monotonic (steady) clock, so timers run in real time; the default
  adds no allocation. The core also provides `ManualClock`, whose reading the
  host controls with `set(std::chrono::nanoseconds) noexcept` and
  `advance(std::chrono::nanoseconds) noexcept` (for tests, lockstep simulation,
  and replay); it starts at 0 and may be set from any thread while the tree
  reads it on the tick thread.
- **Supplying a clock.** `setClock(Clock*)` installs a clock and
  `setClock(nullptr)` restores the default. The tree does not own it; the caller
  keeps it alive while the tree can be ticked. It MAY be called between root
  ticks, also while the root is `Running`; calling it from within a tick is a
  contract violation and MUST be reported as a `LogicError` (raised from
  `setClock`, so from node code it propagates out of `tickOnce`; from a
  `noexcept` tap it terminates).
- **Tick time.** Each `tickOnce` MUST read the clock exactly once, before
  ticking the root; no other tree operation reads it. The tree keeps its own
  **tick time**, a non-decreasing timeline: the first reading after the tree is
  built or a clock is supplied adds nothing, and each later reading adds
  `max(0, reading - previous reading)`; the difference and the running total
  saturate at the representable maximum instead of overflowing. So time stops
  while a clock is paused, a backward step counts as zero (timers resume as soon
  as the clock advances again instead of waiting for it to catch up), and
  swapping clocks
  neither jumps nor rewinds the tree's time; the interval between the last tick
  and the first tick after a `setClock` (even to the same clock) is not counted.
  The tick time starts at 0. Every node ticked or halted during a root tick MUST
  observe that tick's value through `tickTime()`. All elapsed-time rules in this
  document are differences of tick times.
- **Outside a tick.** Between root ticks `tickTime()` (on the tree or a node)
  returns the last tick time (0 before the first `tickOnce`). It advances only
  through `tickOnce` - each iteration of `tickWhileRunning` is one `tickOnce` -
  so nodes ticked another way (for example `executeTick()` on `root()`) see the
  last tick time. A node that belongs to no tree has no tree timeline: each
  `tickTime()` call reads the default clock afresh, so its values have an
  arbitrary origin and may differ within one tick.
- **Tree thread.** (Called the "tick thread" elsewhere in this document.) The
  tree's operations - `tickOnce`, `tickWhileRunning`, `halt`, `setClock`,
  `tickIndex()`, `tickTime()` on the tree or its nodes, and every access that
  reads a node's mutable state (`status()` and so on) - are used from the thread
  that drives the tree, and the clock is read only within `tickOnce`. The host
  serializes these operations (each completes before the next starts); under
  that serialization they MAY run on different threads, for example successive
  timer callbacks of a multi-threaded executor. A `setClock`, `tickTime()`,
  `tickIndex()`, or `status()` read concurrent with a running `tickOnce` or
  `halt` is undefined; only a `setClock` made from within the tick is detected
  (as a `LogicError`). A node that belongs to no tree has no thread restriction.
  Structural information that does not change after the build - `index()`,
  `uid()`, `name()`, `registrationId()`, `category()`, `childCount()` /
  `child(i)`, the port map of `config()`, `Tree::nodes()`, and `root()` - is
  not subject to the serialization above and MAY be read from any thread, as
  long as that `Tree` object is not moved or destroyed concurrently with the
  read. Moving a `Tree` MUST preserve the addresses of the node objects and
  their structural information, and a moved-from `Tree` has no nodes. Changing a
  registration ID after the build is a contract violation.

Notes for hosts (informative):

- The tree never advances a clock. `tickWhileRunning` is a convenience for a
  standalone real-time host: it blocks the calling thread and sleeps in real time.
  A host with its own loop or time source - a ROS executor timer, a simulator
  step callback, a `ManualClock` - calls `tickOnce` itself. Blocking that loop
  can stop the clock from advancing (for example a ROS sim-time clock fed by a
  callback on the same thread), so a waiting timer would never expire.
- A clock may not be valid at start-up (a ROS clock under sim time reads 0
  until the first `/clock` message). If the tree is ticked meanwhile, that 0
  becomes the baseline and the later jump to the real time counts as elapsed,
  expiring running timers. Start ticking, or supply the clock, only once it is
  valid.
- Recording and replay: store `tickTime()` after each `tickOnce`; to replay,
  supply a `ManualClock` set to the recorded value before each `tickOnce`. This
  reproduces the values exactly for one tree instance recorded from its first
  `tickOnce` and replayed into a freshly built tree that gets the `ManualClock`
  before its first `tickOnce` (both timelines then start at 0); a rebuild, such
  as a hot-reload, starts a new timeline at 0.

## Observation and instrumentation

To support the project's differentiators and validation goals - visualization,
record/replay, interactive debugging, and fault injection - the core provides
two optional, passive hooks. Both are **opt-in and off by default**: with
neither registered, a tree's results and status sequences MUST be identical to
the behavior specified elsewhere in this document. They are expressed as observer interfaces (virtual
dispatch), not type-erased callables, so enabling them adds no hidden allocation.

A single status observer and a single pre-tick hook are **tree-scoped**: set
before ticking begins and fixed for the run, reachable from every node's
`executeTick`, and not re-bound while the tree is ticking. Both run on the tree
thread (inside a root tick, or, for the status observer, inside `Tree::halt()`
between root ticks), so they see the same consistent single-threaded view as
blackboard access.

### Status-change observation

The core notifies the observer whenever a node's recorded status **changes** -
when the newly recorded status differs from the node's previous status. An
`executeTick` that records an unchanged status (for example a node that stays
`Running`) does NOT notify. Transitions caused by `halt()` (a `Running -> Idle`
or `Success`/`Failure -> Idle` reset) are status changes and ARE observed, so a
consumer never sees a node stuck at `Running` after a reactive sibling halts it.

Each notification carries a node reference (identify it by `index()`; `uid()` is
diagnostic), the previous status, the new status, and the current tick index.
The **tick index** is a tree-level monotonic counter: it is 0 when the tree is
built, and each `tickOnce` MUST increment it by 1 before the clock read and the
root tick (so the notifications of the first root tick carry 1). If a root tick
that has started ends with an exception, the advance of the tick index and of
the tick time is kept (a call that could not start a tick because there is no
root changes nothing). `Tree::tickIndex()` returns the current value (between
root ticks, the index of the last tick). A notification that happens outside a
root tick (for example `Tree::halt()` between root ticks) carries the last tick
index (0 before the first `tickOnce`). A path other than `tickOnce` (for example
a direct `executeTick()` on a node) does not advance the tick index. Within one
tick index a node may be observed zero or many times (reactive control nodes
re-tick children). The previous status of a node's first-ever notification is
`Idle`.

Status observation is **read-only**: the observer receives status values and a
const node reference, and MUST NOT use it to change a node's status, the tree
structure, or the blackboard. This prohibition is not enforced by type (the
blackboard scope from `config()` is writable even through a const node
reference).

### Pre-tick override hook

Before a node's `tick()` is called, the core consults the pre-tick hook once per
`executeTick` of that node. The hook may either let the tick proceed normally, or
supply a **forced result**, in which case `tick()` is not called for that
`executeTick`. This is the foundation for fault injection (force a chosen node to
`Failure`, to validate error handling), test substitution (replace a node's
behavior with a stub outcome), and pause/breakpoint control for the debugger.

Normative rules for a forced result:

- It is recorded as the node's status through the same path as a real return:
  the same latch of a terminal result, the same `halt()` semantics, and it fires
  the status-change observer exactly as if `tick()` had returned it. Ordering
  within one `executeTick`: the hook resolves, then the status is recorded, then
  the observer is notified.
- It MUST be a value the target node is permitted to return. Forcing `Running` on
  a `ConditionNode` (which is always `Success`/`Failure`), or forcing `Idle` on
  any node, is a contract violation (a `LogicError`), consistent with the
  `tick()`-must-not-return-`Idle` rule.
- When a result is forced, the node's `tick()` and its lifecycle entry points do
  not run for that `executeTick`: no `onStart`/`onRunning` for a
  `StatefulActionNode`, and no worker is launched for a `ThreadedActionNode`. The
  hook does not cancel work a prior real tick already started, so a forced result
  should be used only when the node is not mid-flight (otherwise `halt()` it
  first).

"Changing a node's outcome" is limited to this forced result; the hook never
mutates tree structure. It does not introduce a `SKIPPED` status (see
non-goals): "skip this node" is expressed as a forced `Success`/`Failure`.

### Scope of the core's role

The taps are installed on the `Tree` (`setObserver` / `setPreTickHook`), off by
default. The core provides only the status-change stream and the pre-tick hook
point. Record/replay storage, transport, and the visualization protocol live in
the runner/monitor, outside the core. Timeline playback builds on the status
stream plus the tick time of each tick (see "Time"); deterministic re-execution
needs more from the core (see Open questions).

## factory and tree

- `ActionTreeFactory`: auto-registers the built-in nodes. `registerNodeType<T>(id)`,
  `registerSimpleAction/Condition`, `registerBuilder`, `isRegistered`. The
  built-in IDs are registered from the moment the factory is created, and
  `SubTree` is one of them (`isRegistered("SubTree")` is true). Registering an
  ID that is already registered is a contract violation and MUST throw
  `LogicError`. So a user cannot replace a built-in ID, `SubTree` included,
  with another node.
- Creation is **return-based** (not exceptions):
  - `createTreeFromJson(text) -> Result<Tree>` (rejects a document declaring a
    non-empty `include`)
  - `createTreeFromJson(text, resolver) -> Result<Tree>` (follows `include`)
  - `createTreeFromFile(path) -> Result<Tree>` (filesystem convenience; follows
    `include`)
  - `createTreeFromDefinition(NodeDef) -> Result<Tree>` (single anonymous tree)
  - `createTreeFromDefinition(TreeSet) -> Result<Tree>` (named trees + subtrees)
  - `parseDefinitionFromJson(text) -> Result<TreeSet>` (rejects a document
    declaring a non-empty `include`)
  - `parseDefinitionFromJson(text, resolver) -> Result<TreeSet>` (follows
    `include`, returning the merged named-tree table)
  - `parseDefinitionFromFile(path) -> Result<TreeSet>` (filesystem convenience;
    follows `include`)
  - `NodeDef` is the parsed single-node tree IR (one anonymous tree); `TreeSet`
    is the entry tree plus the named-tree table used to expand `SubTree`
    references.
  - Every entry point that reads document text (`createTreeFromJson`,
    `createTreeFromFile`, `parseDefinitionFromJson`, `parseDefinitionFromFile`)
    MUST return an error Result for a document that violates tree-format.md
    "Strict documents". This includes a document reached through `include`.
  - `createTreeFromDefinition` MUST apply the placement rule of "Strict
    documents" to every `NodeDef` it builds (expands from the root): it returns
    an error Result when a `NodeDef` of type `SubTree` has ports or children or
    an empty subtree id, or when a `NodeDef` of another type has a subtree id
    or a boundary remapping. A `NodeDef` has no "absent field", so the check is
    on whether a non-empty value is present. A named tree that is not reached
    from the root is not checked, as with the other build checks (this differs
    from the document text path, which checks every reached document; the
    difference is intended).
- **Multi-document composition (`include`).** A `SourceResolver` resolves an
  `include` reference to a document: `(ref, from) -> Result<ResolvedDocument>`,
  where `ResolvedDocument` is `{ id, text }`. `ref` is the reference string
  exactly as written in the document whose identity is `from`; the resolver
  returns the referenced document's `text` and a stable canonical `id` (two
  resolutions denote the same document iff their `id`s are equal). The `id` MUST
  be non-empty - the empty identity is reserved for the in-memory entry
  document - and a resolver that returns an empty `id` makes creation return an
  error Result. Composition
  uses `id` as the key to deduplicate a document reached along more than one path
  (merged once, not a duplicate), to detect include cycles (re-entering an `id`
  already on the current include path - including a direct self-include - is an
  error Result), to bound the include path (a path deeper than the tree's
  maximum depth - the entry document counts as depth 1 and each nested `include`
  adds 1 - is an error Result; see the depth bound under Subtrees), and as the
  `from` passed when resolving that document's own
  `include` entries. The entry document's identity depends on the entry call: on
  the `createTreeFromFile(path)` / `parseDefinitionFromFile(path)` paths it is the
  entry file's canonical path (and the `from` for the entry's own `include`
  entries); on the bare `createTreeFromJson(text, resolver)` /
  `parseDefinitionFromJson(text, resolver)` path the entry text is supplied
  directly rather than fetched through the resolver, so the entry has a
  distinguished identity distinct from every resolver-produced `id`, and its own
  `include` entries are resolved with an empty `from` that the resolver interprets
  as the entry context.
  Composition - following `include`, merging the named-tree tables, and detecting
  duplicate names and cycles - is driven entirely through the resolver and
  performs no I/O of its own, so it is host-agnostic (filesystem, in-memory, or
  network). A resolution failure (not found, read error, or a rejected reference)
  returns an error Result that SHOULD identify the failing reference and its
  referring document. `include` is a document-text-level directive resolved only
  on the `*FromJson` / `*FromFile` paths; the `*FromDefinition` entry points
  receive already-merged structures and have nothing to resolve. The resolver-less
  `createTreeFromJson(text)` and `parseDefinitionFromJson(text)` reject a document
  that declares a non-empty `include` with an error Result whose message SHOULD
  indicate that `include` requires a resolver.
- **Filesystem loader (`createTreeFromFile` / `parseDefinitionFromFile`).** These
  supply a filesystem resolver. A reference is resolved against the referring
  file's directory and lexically normalized (resolving `..` without touching the
  disk); the confinement check applies to this normalized path; symlinks on
  existing components are then resolved to form the document's canonical `id`. The
  confinement root is the canonical absolute directory of the entry file - the
  same normalization used for `id`s - computed once and fixed for the whole load
  (a path-traversal guard). A reference whose normalized target falls outside that
  root, a target that escapes it through a symlink, and an absolute reference
  under the default policy each make creation return an error Result; a reference
  whose target does not exist is a not-found resolution failure, not a confinement
  error. Path comparison for both the guard and document identity follows the host
  platform's convention (case and separator), so two path spellings that differ
  only in case are one document (merged once) on a case-insensitive host but two
  (the same tree name in both then a duplicate-name error) on a case-sensitive
  host; a non-filesystem resolver defines its own `id` and is unaffected. The
  `include` format contract, and the open question of relaxing this confinement,
  are in [tree-format.en.md](tree-format.en.md).
- `Tree`: `tickOnce() -> Status`, `tickWhileRunning() -> Status`, `halt()`,
  `root()`, `blackboard()`, `nodes()` (in node index order; see Node model), the
  optional instrumentation taps
  `setObserver(TreeObserver*)` / `setPreTickHook(PreTickHook*)` (off by default;
  see "Observation and instrumentation"), the tick index
  `tickIndex() -> uint64_t` (see "Status-change observation"), and the time
  source `setClock(Clock*)` / `tickTime() -> std::chrono::nanoseconds` (system
  monotonic clock by default; see "Time"). The core also provides `Clock` and
  `ManualClock`.

## Open questions

- Whether the numeric conversion of `convertFromString` accepts notations
  outside the JSON number grammar (whitespace before the number, a `+` sign,
  leading zeros, and for float/double hexadecimal notation, `inf`/`nan`, and a
  decimal point without digits), whether a value too close to zero to be
  represented as a normal float/double value is a failure, and whether the
  conversion is independent of the numeric locale (`LC_NUMERIC`) ("blackboard
  and port"). Candidate rule: accept only the JSON number grammar, independent
  of the locale.
- A pre-tick hook forcing `Running` on a `ThreadedActionNode` with no worker in
  flight launches none; what the next real tick returns is unspecified (after a
  halted activation it may observe that activation's discarded result).
  Candidate rule: a contract violation whose next real tick returns `Failure`.
- What deterministic re-execution needs from the core beyond tick time and the
  node index: halting a node whose result was forced without running its user
  halt code, a way to record blackboard writes (forced leaves skip theirs), and
  per-tick seams (tick begin/end notifications) for a passive recorder that does
  not drive root ticks itself - [../design-backlog.en.md](../design-backlog.en.md).
  (The wire shape of the status stream and the serialization of the tick time
  are defined by [protocol.en.md](protocol.en.md).)
- An optional event-driven **wake-up signal** so a completing `ThreadedActionNode`
  can prompt an immediate re-tick instead of waiting for the next poll (reduces
  result latency; optional, off by default) - [../design-backlog.en.md](../design-backlog.en.md)
- Whether to introduce a node manifest (port declarations) -
  [tree-format.en.md](tree-format.en.md)
- Scope convenience features deferred for now: same-name auto-forwarding
  (autoremap) and explicit root/global scope access syntax (e.g. `{@key}`).
  Isolation by default (explicit remapping only) is the adopted baseline; these
  would be additive. Boundary remapping syntax is a contract -
  [tree-format.en.md](tree-format.en.md)

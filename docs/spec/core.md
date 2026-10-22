# spec: core (execution engine)

> Status: written

## Purpose

The normative spec of the engine that builds and runs behavior trees. It defines
status, the node model, built-in node behavior, and the contracts and invariants
of data flow.

## Scope and non-goals

- **Scope**: status, the node model and lifecycle, the return rules of built-in
  nodes, blackboard/port, factory, tree execution.
- **Non-goals**: subtrees, scripting/pre-post-conditions, the SKIPPED status,
  logging/visualization, additional nodes (IfThenElse, etc.). The node manifest
  is covered in [tree-format.md](tree-format.md).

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
  - `virtual void halt()`: stops a `Running` node and its descendants, resetting
    to `Idle`.
  - `status()`, `name()`, `uid()`, `registrationId()`, `config()`.
  - `getInput<T>(key) -> std::optional<T>`, `setOutput<T>(key, value) -> bool`.
- **Category (`NodeCategory`) and child-count invariants** (enforced at tree
  creation):
  - `Leaf`: 0 children.
  - `Control`: 1 or more children.
  - `Decorator`: exactly 1 child.
- Children are owned by `Tree` via `unique_ptr`, and control/decorator nodes
  point at them with non-owning raw pointers.

### Leaf node bases

- `ActionNode` (synchronous/asynchronous, may return `Running`), `ConditionNode`
  (always `Success`/`Failure`).
- `StatefulActionNode`: the async standard. `onStart()` from Idle, `onRunning()`
  from Running, `onHalted()` on halt while Running. Neither may return `Idle`.
- `SimpleActionNode`/`SimpleConditionNode`: `std::function<Status(TreeNode&)>`
  wrappers.
- `ThreadedActionNode`: an opt-in action for a genuinely blocking call that
  cannot be chunked into ticks; it runs the work on a worker thread and reports
  completion through the tick interface. See "Threaded actions" below.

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

Caveats: the worker operates on the input snapshot and does not see blackboard
changes made while it runs (no mid-flight reactivity); each activation uses a
thread (prefer a bounded thread pool); a subtree using threaded actions is no
longer deterministic in timing. Use `StatefulActionNode` whenever the work can
be chunked into ticks.

## Built-in node return rules (normative)

Control nodes:

- `Sequence`: tick from the front. On a child `Failure`, immediately `Failure`
  (reset progress). If all `Success`, `Success`. Remembers the `Running`
  position.
- `SequenceWithMemory`: same, but does not reset progress on `Failure` (on the
  next tick, resume from the failed child).
- `Fallback`: on a child `Success`, immediately `Success`. If all `Failure`,
  `Failure`. Remembers the `Running` position.
- `ReactiveSequence` / `ReactiveFallback`: re-evaluate from the start every
  tick. Children other than the `Running` child are halted.
- `Parallel`: tick all children in one tick. `Success` if success count >=
  success threshold; `Failure` if failure count >= failure threshold (or the
  success threshold can no longer be met); otherwise `Running`. Threshold ports:
  `success_count` (default -1 = all), `failure_count` (default 1). A negative
  value is relative to the child count.

Decorator nodes:

- `Inverter`: `Success` <-> `Failure`, `Running` passes through.
- `ForceSuccess`/`ForceFailure`: `Running` if the child is `Running`, otherwise
  `Success`/`Failure` respectively.
- `KeepRunningUntilFailure`: `Running` while the child keeps succeeding,
  `Failure` on failure.
- `Repeat` (port `num_cycles`, default 1, -1 = infinite): repeat until the child
  succeeds the given number of times. Immediately `Failure` on a child failure.
- `RetryUntilSuccessful` (port `num_attempts`, default 1, -1 = infinite): retry
  on a child failure. `Success` on success, `Failure` when exhausted.
- `Timeout` (port `msec`): on exceeding the time limit, halt the child and
  return `Failure`.

## blackboard and port

- `Blackboard`: string key -> `BlackboardValue` storage, where `BlackboardValue`
  is a bounded `std::variant` over the fixed built-in value types (the types
  `convertFromString` supports). No `std::any`, so no RTTI and no hidden
  allocation. The store is internally synchronized (mutex) and `get` returns a
  value by copy, so it is safe to access from more than one thread. Each
  blackboard optionally has a **parent scope** (see Scope below). `set<T>`
  (`T` must be a `BlackboardValue` alternative) / `setValue` / `get` /
  `contains` / `clear`.
- A port value is either a **literal** or a **blackboard pointer `{key}`**.
  `getInput<T>` parses a literal via `convertFromString<T>`, and for `{key}`
  looks it up in the node's scope (as-is if stored as T, converted if a string).
- `convertFromString<T>` built-in support: string, int, long, unsigned, unsigned
  long, float, double, bool. Extend to custom types with a specialization.

### Scope

A blackboard is not a single global but a per-**scope** unit. Like a function's
local variables, a subtree has its own scope and exchanges data with the outside
only through the ports it declares.

- A tree starts with a single **root scope**. A subtree creates a **child
  scope**.
- A node's port `{key}` is looked up in **the scope the node belongs to**.
- **Isolation by default**: a key created in a subtree is by default a
  **private key** that exists only in that scope. To share it with the outside,
  it must be **explicitly remapped** at the scope boundary (the subtree entry
  point). Like function parameters, only remapped keys are connected to the
  parent scope's keys.
- Scopes form a **chain** (child -> parent -> ... -> root). A remapping binds a
  child-scope key to a parent-scope key.
- A tree without subtrees has only the root scope, and all nodes share it
  (behaving identically to a single blackboard). In other words, scope is a
  backward-compatible superset of the previous behavior.
- The **declaration syntax** for boundary remapping (child port <-> parent key)
  and the subtree representation are defined in [tree-format.md](tree-format.md).

## factory and tree

- `ActionTreeFactory`: auto-registers the built-in nodes. `registerNodeType<T>(id)`,
  `registerSimpleAction/Condition`, `registerBuilder`, `isRegistered`.
- Creation is **return-based** (not exceptions, see
  [../cpp-coding-guidelines.md](../cpp-coding-guidelines.md)):
  - `createTreeFromJson(text) -> Result<Tree>`
  - `createTreeFromDefinition(NodeDef) -> Result<Tree>`
  - `parseDefinitionFromJson(text) -> Result<NodeDef>`
- `Tree`: `tickOnce() -> Status`, `tickWhileRunning() -> Status`, `halt()`,
  `root()`, `blackboard()`, `nodes()`.

## Open questions

- The form of status-change callbacks/signals (a prerequisite for monitoring,
  replay, debugger) - [protocol.md](protocol.md),
  [../design-backlog.md](../design-backlog.md)
- The form of the pre-tick override hook (a prerequisite for fault injection,
  breakpoints)
- Whether to introduce a node manifest (port declarations) -
  [tree-format.md](tree-format.md)
- Scope boundary remapping syntax, whether to provide same-name auto-forwarding
  (autoremap), explicit root/global scope access syntax (e.g. `{@key}`), and the
  rule for output ports writing to the parent scope -
  [tree-format.md](tree-format.md)
- Whether to introduce subtrees, scripting/pre-post-conditions, the SKIPPED
  status

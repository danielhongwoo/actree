# Decision log

*This is the English translation of the Korean original [decisions.md](decisions.md). On any divergence the Korean wins.*

<!-- status: written -->

Records settled decisions with a short rationale. If a decision is reversed or
changed, update this log.

- **Implement the BT engine ourselves**. BehaviorTree.CPP is treated
  as a reference only (MIT). Reason: the web-based monitor and remote editing
  are the differentiators.
- **Implementation language is C++17.** The core avoids external dependencies by
  default, but may adopt a **minimal, policy-compliant** library where writing it
  by hand adds risk with little value (see the dependency policy in
  [external-libraries.en.md](external-libraries.en.md)): simple, no reliance on
  exceptions, controlled/bounded allocation, permissive license. Test-only deps
  (GoogleTest) are exempt.
- **JSON parsing uses the vendored yyjson library (MIT)** instead of a hand-
  rolled parser. Reason: robustness (Unicode, number precision, deep nesting)
  and it clears the dependency policy - no exceptions (C error codes),
  single-file and auditable, and it also serializes (reusable for the planned
  web transport). It allocates with the C runtime by default; this is
  policy-compliant because parsing happens only at tree build, never on the tick
  path (and yyjson can be put on a fixed pool via `yyjson_alc_pool_init` if
  parse-time determinism is ever required - not done today). Evaluated against
  jsmn / RapidJSON SAX / PicoJSON and others in
  [external-libraries.en.md](external-libraries.en.md); nlohmann/json and simdjson were
  rejected for exceptions / per-element allocation / size.
- **Unify the async action model**. No coroutine variants; the engine
  core is single-threaded and long-running work is tick-based (returns RUNNING).
  Reason: to resolve the "unclear structure" complaint. (Refined: an
  opt-in thread-backed node is added for blocking work - see below.)
- **Add an opt-in thread-backed action node (`ThreadedActionNode`) for blocking
  work**. The tick-based model (`StatefulActionNode`) stays the
  default and the core stays single-threaded; `ThreadedActionNode` is an opt-in
  exception for work that is genuinely blocking and cannot be chunked into ticks
  (a blocking syscall, a slow synchronous call). Contract: the worker thread does
  not touch the blackboard (inputs snapshotted on the tick thread, result written
  on the tick thread, so blackboard access stays confined to the tick thread);
  large data goes through a user-owned side channel; `halt()` is cooperative
  (signal cancellation then join); exceptions are caught at the worker boundary
  and surface as `Status::Failure`. Reason: pure tick-based cannot wrap an
  uninterruptible blocking call without stalling the tree. Trade-off: a subtree
  using threaded nodes loses timing determinism and steps outside the strict
  MISRA concurrency posture, so it is opt-in and used sparingly.
- **Blackboard stores a bounded `std::variant`, mutex-synchronized, with a
  copy-returning accessor**. Replaces `std::any` (which pulls in
  RTTI and hidden allocation, both MISRA-restricted) with a `std::variant` over
  the fixed built-in type set that `convertFromString` supports (`bool`, `int`,
  `long`, `unsigned`, `unsigned long`, `float`, `double`, `std::string`).
  `set<T>` `static_assert`s `T` is one of them. The store is guarded by an
  internal `std::mutex`, and the read accessor returns a value **by copy**
  (`std::optional<BlackboardValue>`) rather than a pointer into storage - a
  pointer read outside the lock would race a concurrent write, so returning by
  copy is what makes the lock sufficient (cheap because the variant is small).
  Reason: RTTI-free static typing keeps allocation off the hot path, and the
  variant - being a small value type, unlike `std::any` - lets the blackboard be
  genuinely self-synchronized instead of relying only on the tick-thread-only
  contract. Trade-off: the value type set is fixed at compile time (plugin types
  and a templated `Blackboard<Types...>` remain open - see design-backlog item
  4).
- **BT.CPP v3/v4 feature review: bake in instrumentation hooks, queue selected
  convenience nodes, keep scripting / `SKIPPED` / queue-ports as non-goals**.
  Reviewed both versions against the simple-and-explicit, reliability posture,
  weighing visualization / record-replay / debugging / validation. Adopted into
  the core design: two optional, zero-cost-when-unused taps - a status-change
  observer and a pre-tick override hook - as the shared foundation for the
  monitor, record/replay, the debugger, and fault injection (see core.md
  "Observation and instrumentation"). Queued as candidate built-in nodes
  (design-backlog): `RunOnce`, `ParallelAll`, `TryCatch`, alongside the
  already-planned `IfThenElse`/`WhileDoElse`/`Switch`/`Delay`/`SetBlackboard`
  (all eight have since been specified).
  Kept as non-goals: the scripting language with pre/post conditions and the
  `SKIPPED` status (they work against the simple/explicit model), queue-based
  ports (`Loop`/`ConsumeQueue`/`PopFromQueue` - would need a queue value type the
  bounded-variant blackboard does not have), `ManualSelector` (interactive), and
  XML. `CoroActionNode` stays rejected. Reason for the split: instrumentation is
  cheap to design in now and expensive to retrofit, whereas the convenience nodes
  are additive later; scripting/SKIPPED are the sharpest philosophy clash.
- **Time comes from an injectable, tree-scoped clock, read once per tick, and
  accumulated into a non-decreasing tree timeline**. `Timeout`, `Delay`, and
  user nodes measure elapsed time as differences of the **tick time**: one clock
  reading per root tick, of which the tree adds only the non-negative delta to
  its own timeline. The clock is an abstract interface (`now() noexcept`, which
  should not allocate - the same posture as the instrumentation taps); the
  default is the platform monotonic clock (real-time behavior unchanged), and
  the core ships a `ManualClock` for tests, lockstep simulation, and replay.
  Reason: record/replay, simulation, the debugger, and tests need reproducible
  time-based decisions; one reading per tick means a recorder stores one value
  per tick, and every node in a tick sees the same time. Accumulating deltas
  keeps timers live when a clock steps backward (simulator reset, looping log -
  routine in ROS) and makes swapping clocks seamless, so no epoch or quiescence
  rules are needed. Trade-off: within one tick time does not advance, a backward
  step loses that interval, and a manual clock must be advanced by the host.
  Rejected: reading the clock at each use (all readings would have to be
  recorded and replayed in order); keeping wall-clock time only (untestable
  without sleeps, unreplayable); using the raw reading clamped to be
  non-decreasing (freezes every timer after a backward step until the clock
  catches up); clock epochs with per-run re-basing (complex, invisible to user
  nodes, and not replayable from tick times alone); passing time into
  `tickOnce(now)` instead of a clock object (simpler, but the time source could
  not be injected once for `tickWhileRunning` or for code that calls
  `tickOnce()` it does not own). `Timeout` now follows `Delay`: an absent,
  non-integer, negative, or out-of-range `msec` at the start of a run reads as
  the default 0 (fail at once) instead of reusing the last value seen; the limit
  was already fixed per run. See core.md "Time".
- **Monitor protocol v1: JSON messages, per-tick batching, the live stream and
  the log are the same messages, and nodes are identified by a pre-order
  index** (protocol.md). For each root tick the producer (runner) emits one
  `tick` message carrying that tick's tick time, the root result, and every
  status change the core observer reported during that tick, in order; a run
  starts with a `tree` snapshot holding the structure and current statuses,
  and the same snapshot serves resync and late join; the log is JSON Lines of
  the same messages. Nodes are identified by the node index the core assigns at
  build time (the pre-order of the fully expanded tree). Reason: per-tick
  batching carries the tick boundary and tick time in the wire format naturally
  (a tick with no changes is still one message), bounds the number of live
  frames and log lines by the number of ticks, and gives the consumer a single
  state-reconstruction rule; with live and log identical, the monitor and the
  replayer share interpretation code; a pre-order index is the same in any
  process when the expanded node graph is the same, so unlike the process-local
  `uid` it stays valid across logs; JSON is already the choice for tree
  definitions and web transport, and yyjson supports serialization. The default
  live binding is WebSocket text messages (browsers support it natively and it
  preserves message boundaries and order); the log is JSON Lines (append per
  line, and recovering from a truncated last line is simple). The node index is
  stable only within the same definition and does not solve matching nodes
  before and after a structural edit (hot reload) (design-backlog item 3).
  Rejected: one message per change (the tick boundary is invisible and there is
  nowhere to carry the time of a tick without changes); identifying by `uid`
  (process-local and different on every rebuild); SSE/HTTP polling (a
  bidirectional request is needed); length-prefixed binary framing (loses
  readability and tool compatibility). A binary encoding is not adopted in v1
  and will be revisited if a need is confirmed (protocol.md Open questions).
  For control commands, only the observation-only request/response envelope
  and `resync` are defined; the rest is open.
- **Tree definition format is JSON**. Reason: natural fit for web
  transport and editing (fitness for purpose over handwriting brevity).
- **Named trees merged through `include` share one flat namespace**.
  Per-document namespaces and qualified tree names (`lib::Grasp`) were
  considered and declined. A name clash is resolved by renaming (merged once
  per document identity, no silent override; tree-format.md "Includes").
- **Tree documents are checked strictly** (user decision, 2026-12-08). An
  undefined field, a misplaced field (`ports` on a `SubTree`, `id`/`remap` on
  any other node), a field of the wrong type, and a duplicate key in one object
  are all build errors (tree-format.md "Strict documents"). Reason: a typo in a
  field name must not silently produce a different tree, and adding a field
  later (e.g. the on-hold inline ports) must not change the meaning of existing
  documents. Ignoring unknown fields was considered and declined. If a document
  needs extra information for tools (e.g. editor layout), a dedicated field is
  defined at that point.
- **`SubTree` is a built-in registered ID, and a registered ID cannot be
  registered again** (`LogicError`). Reason: the build expands `SubTree`
  itself, so a node a user registers under the same ID is never used. It is
  rejected at registration instead of being accepted and silently ignored.
- **Prefer return-based error handling (`Result<T>`) over exceptions**.
- **Project / library / namespace name = `actree`; brand = Actree (ActionTree)**
  (user decision). The factory class is `ActionTreeFactory`. Node
  names and other standard, descriptive BT API names (e.g. `register*`,
  `createTreeFrom*`, `tickOnce`) are kept even where they overlap with
  BehaviorTree.CPP; only the identity names (project and factory class) are
  rebranded. History: an earlier provisional name `btcore` was changed to
  `core`, then finalized as `actree`.
- **Process/doc rules live in CLAUDE.md, specs in docs/spec, undecided design
  in design-backlog, requirements/vision in prd.md**.
- **Docs under `docs/` and `docs-for-agent/` are written in Korean
  (authoritative), with an English translation next to each file** (user
  decision, 2026-10-27; reverses the 2026-10-21 "English, ASCII only" rule and
  the 2026-10-24 "English authoritative, Korean translation" convention). The
  Korean text is the default file `<name>.md`; the English translation is the
  sibling `<name>.en.md`, which follows the Korean and loses on divergence.
  Reason: the project owner writes and reviews in Korean, so the reviewed text
  should be the Korean one; the English stays for reach. English text (the
  `.en.md` files, README.md, CLAUDE.md, code comments, commit messages) stays
  ASCII only, enforced by `scripts/check_docs_ascii.py`, shared by the
  doc-check skill, the PostToolUse hook, manual runs, and CI; the Korean files
  are skipped by that check.
- **Hot-reload uses a "BT restart" approach**. When applying a
  remote edit the process is not restarted (no recompile/process restart), but
  **the tree is rebuilt and restarted from the beginning**. In-progress runtime
  state (node progress values, in-progress async actions) is **not preserved**.
  Reason: state-preserving structural editing is complex and risky (node
  identity, state migration, async handover), whereas a restart is simple and
  safe. (Detail: whether to preserve or clear the blackboard on restart is still
  to be decided.)
- **Do not adopt a full exception ban (strict noexcept / `-fno-exceptions`);
  considered and deferred**. Keep the current "disciplined
  exceptions + `Result<T>`" stance (public fallible APIs do not throw;
  exceptions only for contract violations/boundaries). Rationale: a BT is a
  higher-level coordination layer, so hard real-time and code-size pressure are
  weak, and zero-cost exceptions have no cost on the normal path. A full ban is
  only genuinely warranted by a specific certification requirement (e.g. JSF++
  AV Rule 208 bans exceptions, whereas AUTOSAR C++14 and the MISRA line allow
  disciplined exceptions), and it is currently uncertain whether such a
  requirement applies. Since the public boundary is already `Result`-based, the
  cost of switching to `-fno-exceptions` later (if a certification requirement
  is confirmed) is small. Until then, do not escalate. (As a partial rule,
  destructors/move/callbacks are noexcept; see the coding guidelines.)
- **Baseline coding standard stays C++ Core Guidelines; MISRA C++:2023 was
  considered and not adopted**. On paper MISRA C++:2023 is a strong
  fit (it targets C++17, consolidates AUTOSAR C++14, and suits safety-relevant
  robotics), but it is a paid standard whose real enforcement needs commercial
  analyzers, whereas the C++ Core Guidelines are free and well supported by the
  tooling we already use (clang-tidy `cppcoreguidelines-*`). Reason: keep rule
  enforcement practical with free tooling. Even so, the high-risk constructs
  MISRA restricts (`std::any`, `std::function`, exceptions, recursion, dynamic
  allocation) follow stricter MISRA C++:2023-informed project rules in the
  coding guidelines, enforced by review. Revisit full conformance if a
  certification/robotics requirement makes it necessary; that would also require
  a deviation process and refactoring those same constructs.

- **Code style follows the Google C++ Style Guide; rules/design follow the C++
  Core Guidelines**. Google is adopted for style only (formatting,
  naming, layout; enforced by clang-format with the Google base). Google's
  non-style rules are not adopted - most notably its exception ban; exception
  policy stays with the Core Guidelines and the coding guidelines. Reason:
  Google style has strong free tooling (clang-format), while design/safety rules
  stay with the Core Guidelines.

A more compact JSON schema (string leaf shorthand, inline ports) is a pending,
unsettled item. See the tree definition format spec for details.

# Design backlog (undecided items)

*This is the English translation of the Korean original [design-backlog.md](design-backlog.md). On any divergence the Korean wins.*

A place to keep **candidate features and open questions whose design is not yet
settled**.

- Once a direction and implementation scope become clear enough, remove the item
  from here and promote it to the roadmap in [`prd.md`](requirements/prd.en.md) or to the
  relevant component spec.
- Roadmap items with a decided direction live in [`prd.md`](requirements/prd.en.md); settled
  decisions live in [`decisions.md`](decisions.en.md) (e.g. replay, fault
  injection).

Status labels: `idea` (only evaluated) / `deferred` (valuable, needs more
design) / `blocked` (needs a prerequisite).

---

## 1. Interactive debugger (deferred)

Attach to a running BT to debug with pause / resume / next / step in / step out,
and breakpoints.

**Value**: BTs are hard to debug from logs alone. Step debugging synchronized
with a visual tree is powerful. It shares infrastructure with replay and fault
injection (status-change callbacks, pre-tick hooks, a WebSocket control
channel). Users are the developers who author BTs / QA / robot commissioning.

**Open questions that need thought**:
- Step granularity: tick-level (time axis) and node-level (space axis; step
  in/out/over) - which one, or both.
- Physical meaning of pausing (robot safety): simulation only vs real hardware
  ("hold last command" vs "safe hold").
- Time during pause/step: the mechanism is decided (a supplied clock, see the
  decision log and core.md "Time"); open is the debugger's policy - freeze time
  while paused, or advance it manually per step.
- Implementing a mid-tick stop: a condition-variable gate vs turning traversal
  into an iterator/coroutine (judge the rewrite cost).
- Session/permissions: multiple observers, and the authority to stop a running
  robot remotely.
- Choosing the top use scenario (simulation debugging / field commissioning /
  QA recovery validation / bug reproduction).

**Recommended phases (value vs cost)**: 1) pause/resume + tick step, 2)
breakpoints (reuse the pre-tick hook), 3) node-level step in/out (needs a
mid-tick stop; high cost).

---

## 2. Node manifest + BT static analyzer (idea; manifest is a prerequisite = blocked)

Introduce a per-node-type **port declaration (manifest)**, and on top of it a
linter that **checks a declarative BT (JSON) without running it**.

**The manifest is the key lever**: declare port name/direction (in/out)/type
(see BT.CPP `providedPorts()`). It enables not only static analysis but also
**web editor autocomplete/validation** and **automatic documentation
generation** - a foundational feature that unlocks all three.

**Static checks (severity error/warning)**:
- Placing an undefined node type (error) - possible even without a manifest
  (some cases are caught at build time today).
- Port existence/type mismatch (error) - needs a manifest.
- Blackboard def-use: a key that is read but never written = uninitialized
  (error); a key that is written but never read = unused (warning) - needs a
  manifest.
- Subtree data-flow validation - needs subtree support in place first.
- Infinite retry patterns (`-1`, etc.) warning; missing failure handling
  warning (heuristic).

**Architecture**: `analyze(NodeDef tree, node registry) -> diagnostics`. A pure
function; no instantiation or ticking required. Wired into both CI and the web
editor (inline warnings).

**Limits (honest)**: the blackboard uses string keys (see item 4), so static
type checking is only as precise as the manifest declarations. Keys computed at
runtime and truly infinite loops (the halting problem) can only be handled with
patterns/heuristics.

**Prerequisite**: introducing the node manifest.

---

## 3. Preserving runtime state across a live tree edit (hot-reload) (idea; not pursued for now)

> Decided (2026-10-21): hot-reload uses the **BT restart approach** (no state
> preservation). The below records the challenges of a "state-preserving"
> variant should we pursue it later; **we do not pursue it now**. See the
> decision log.

When applying a structural edit to a running tree, the core challenge is **how
to handle runtime state**. Even without a recompile (data-driven rebuild), it is
entangled with C++ runtime state.

**What is hard**:
- **There is a lot of runtime state**: node status (which node is RUNNING),
  control-node progress (sequence index, SequenceWithMemory position, Parallel
  completion set, Repeat/Retry counters), a StatefulAction's **in-progress async
  work** (robot moving, awaiting a response), blackboard values, custom node
  members.
- **Rebuild = discard state**: rebuilding from JSON reinitializes nodes to Idle,
  so in-progress work is dropped. If the robot is moving, this is a safety issue
  (the in-progress action needs onHalted cleanup; physical motion must stop).
- **Node identity/matching problem**: to continue state you must map "which node
  before the edit is the same node after". Structural edits add/remove/move
  nodes, so without stable node IDs the old->new mapping is unstable.
- **In-progress async actions**: replacing a RUNNING StatefulAction forces a
  choice between halting (safe but loses progress) and having the new node take
  over the in-progress work (hard).

**What we can handle (an honest breakdown)**:
- **Live editing of values/parameters**: structure unchanged, only port
  values/blackboard change -> easy and safe. (First goal.)
- **Blackboard values**: independent of structure, so mostly preservable across
  a rebuild.
- **Structural editing**: reset/restart at a safe point (between ticks / when
  idle) is the default. The state-preserving variant (stable node IDs +
  per-node state migration + structural-change reconciliation) is complex, so it
  is advanced/lower-priority.
- **Robot safety**: replacing the tree during physical motion needs rules like
  "apply only under a safe hold or when idle" (shared with the pause-safety
  discussion of the [interactive debugger](#1-interactive-debugger-deferred)).

**Prerequisites/related**: stable node IDs (identity), applying at a safe point
(runner tick control), status callbacks (runner).

---

## 4. Blackboard representation: RTTI-free static typing (storage decided; extensions open)

> Decided (2026-10-22): the blackboard stores values in a **bounded
> `std::variant`** over a fixed set of built-in types, replacing `std::any`.
> Access is **mutex-synchronized** and returns values **by copy** (not by
> pointer into storage). The remaining items below (templated type set, plugin
> types, build-time slot resolution) stay open. See the decision log.

The blackboard previously stored values in `std::any`, which depends on
`type_info` (RTTI) and hidden dynamic allocation - both restricted by the MISRA
C++:2023-informed rules (see the coding guidelines). Since the set of port value
types is known at compile time, the blackboard is statically typed, avoiding
RTTI and keeping allocation out of the hot path.

**Chosen: bounded `std::variant`.** Each value is a `std::variant` over the
fixed built-in type set (`bool`, `int`, `long`, `unsigned`, `unsigned long`,
`float`, `double`, `std::string` - the types `convertFromString` supports).
`set<T>`/`get<T>` use the variant alternatives directly (`std::get_if<T>`);
`set<T>` `static_assert`s that `T` is one of them. Lifetimes are handled by the
variant. Cost: every slot is sized to the largest alternative (minor here - the
widest alternative is `std::string`), and the type set is fixed at compile time.

**Synchronization and the accessor shape.** The store is guarded by an internal
`std::mutex`. Crucially, the read accessor returns a value **by copy**
(`std::optional<BlackboardValue>`), not a pointer into the map: a pointer read
outside the lock would be a data race (and could dangle across a concurrent
write). Returning by copy is what makes the mutex actually sufficient, and it is
cheap because `BlackboardValue` is a small bounded variant. (With `std::any` the
former pointer-returning accessor was only safe under the tick-thread-only
contract; the variant lets us make the store genuinely self-synchronized.)

**Considered and not taken: per-type maps (typed columns)** - one
`unordered_map<key, T>` per type held in a tuple, dispatching at compile time.
No per-slot size waste, but it spreads one logical key across several maps
(a key's type is implied by which map holds it; wrong-type access silently
misses) and complicates "does this key exist" / iteration. The variant keeps a
single `key -> value` map, which is simpler and matches the small type set.

**Rejected**: a raw arena with an offset/type-id descriptor table. It packs
tightly, but the gain is small against the cost (`reinterpret_cast`, alignment,
object-lifetime management for non-trivial types, strict-aliasing handling), and
those are themselves MISRA-sensitive.

**Reaffirmed (storage re-examined 2026): keep the bounded variant.** Per-type
maps buy little here - the widest alternative is `std::string`, so the variant's
per-slot size waste is small - while costing key-identity complexity, so they
stay not-taken. Two boundaries are intentional, not gaps:
- **Large values go off the blackboard, through a user-owned side channel** (an
  immutable snapshot behind a `shared_ptr`, etc.), as the Objectives and the
  `ThreadedActionNode` contract already state. Putting bulk data in the variant
  would make the copy-returning accessor copy it on every read.
- **A hybrid "small types in the variant, user types in `std::any`/a tag+cast"**
  is rejected: it reintroduces RTTI or `reinterpret_cast`, which the MISRA-
  informed rules forbid. If first-class user-defined blackboard values are ever
  needed, the posture-preserving path is the templated `Blackboard<Types...>`
  below (a closed, compile-time-extensible set), not type erasure.

**Still open (not part of this decision)**:
- **Build-time slot resolution**: resolve a port's `{key}` to a concrete
  slot/handle once at tree build, and do direct typed access at tick time (no
  string lookup on the hot path). Independent of the storage choice; not yet
  implemented.
- Fixed built-in type set vs a templated `Blackboard<Types...>` (the latter is
  more flexible but templatizes `TreeNode`/`Tree`, a large core-API ripple).
- Plugin-introduced value types unknown at compile time (a closed type set
  cannot hold them).
- Relation to the node manifest (item 2): declared port types would drive the
  resolution above.

---

## 5. Flowchart / control-flow view for non-experts (idea)

Reading a behavior tree needs prior knowledge (tick semantics, node categories,
the `Running` state). For non-experts, rendering a tree as a familiar
**flowchart** lowers the barrier. Expose this in Actree as an exporter (tree
definition -> diagram text) and, later, a view in the web tooling.

**Value**: makes a tree legible to stakeholders who do not know BTs (operators,
QA, product). Pairs with the web tooling (item on the roadmap) and the node
manifest (item 2), which would supply richer decision/port labels.

**Architecture (independent of the core)**: a pure function over the data-level
tree (`NodeDef` / JSON) -> diagram text; no node instantiation or ticking. Same
shape as the static analyzer (item 2). First output target: **Mermaid**
(`flowchart`), since it is text-only (no new dependency), already used in the
docs, and renders on GitHub and in the planned web UI. SVG / interactive web
rendering can come later.

**Two candidate targets** (pick one, or offer both):

- **Structure mirror (tree/graph)**: render the node tree with category-styled
  boxes. Faithful and trivial, but still "BT-shaped" (a `Sequence` is still a
  `Sequence` box) - close to what the live monitor will draw, so it helps
  experts more than newcomers.
- **Control-flow flowchart (reinterpret semantics)**: map `Sequence` to chained
  steps with "on failure -> exit" branches, `Fallback` to "try; on failure, next
  alternative", `Condition` to a decision diamond, `Repeat`/`Retry`/`Inverter`
  to loops/guards. This is the intuitive one for laypeople, but it is **lossy**:
  `Parallel` (fork/join), reactive re-evaluation (each-tick loop-backs), and the
  `Running`/async model have no clean flowchart analog.

**Key constraint/risk**: a classic flowchart assumes sequential control flow,
whereas a BT is tick-based and reactive. The reactive/parallel/async parts are
exactly where flowchart intuition breaks, so a "faithful" control-flow flowchart
is only possible for the Sequence/Fallback/Condition/Action subset; the rest
needs either an honest approximation or an explicit "not representable here"
marker to avoid misleading a non-expert.

**Open questions**:
- Which target (structure mirror vs control-flow vs both).
- How to represent `Parallel`, reactive re-evaluation, and `Running`/async
  without misleading a reader.
- Output format and home: Mermaid-text exporter first (CLI / library) vs a view
  inside the web tooling.
- Static only vs **live-status overlay** (highlight the active path during a
  run) - the overlay ties reactive runtime state to a static layout, which is
  the hard part; it shares infrastructure with the web monitor and the
  interactive debugger (item 1).

---

## 6. Candidate features from the BT.CPP v3/v4 review (idea)

Outcome of reviewing BT.CPP against actree's philosophy (see the decision log).
The instrumentation hooks were adopted into the core spec; the items below are
the ones that fit but still need their own design/implementation scope.

**Candidate built-in nodes** (structural, no scripting, bounded - all fit):

- None remain: `RunOnce`, `IfThenElse`, `WhileDoElse`, `Switch`, `Delay`,
  `ParallelAll`, `TryCatch`, and `SetBlackboard` were all promoted into the core
  spec, and `ManualSelector` is a non-goal (interactive; see decisions.md).

**Optional wake-up signal** (execution efficiency): let a completing
`ThreadedActionNode` prompt an immediate re-tick instead of waiting for the next
poll, cutting result latency. Optional and off by default; dependency-free. Open:
the API and how it interacts with the single-threaded tick loop (runner-level).

**Entry-updated reactivity + blackboard stamping**: a monotonic per-entry update
stamp on the blackboard, enabling "run only if this key changed" nodes (BT.CPP's
`SkipUnlessUpdated` / `WasEntryUpdated`) and richer record/replay (what changed,
when). Fit: reactivity without scripting, and it directly aids replay. Cost: a
stamp field per blackboard entry; and the "skip when unchanged" variant wants a
no-op outcome that actree currently lacks (ties to the `SKIPPED` non-goal) - so
the node set must be chosen to return a defined `Success`/`Failure`/`Running`
instead.

---

## 7. `<filesystem>` link dependency from `createTreeFromFile` (constraint; low priority)

The multi-document `include` loader puts the filesystem convenience
(`createTreeFromFile` / `parseDefinitionFromFile`) in the core library, which
pulls in `<filesystem>`. C++17 makes it available, but it is not header-only at
link time on older toolchains: GCC < 9 needs `-lstdc++fs` and libc++ < 9 needs
`-lc++fs`. The core is otherwise deliberately near-dependency-free and
C++17-portable (easy to adopt elsewhere, e.g. ROS), so downstream adopters on
those toolchains must add the link flag; modern toolchains need nothing. Recorded
as a constraint only - the decision (filesystem convenience in the core) stands.

---

## 8. Deterministic re-execution prerequisites in the core (deferred)

Timeline playback needs only the status stream and the per-tick tick time (core
"Time"). Re-executing a recorded run - rebuilding the tree and ticking it so it
makes the same decisions, with leaf results forced through the pre-tick hook -
needs more from the core, found while reviewing the clock design:

- (Resolved, see the decision log) Stable node ids: the core assigns the
  pre-order index of the fully expanded tree as the node index `index()`, and
  the protocol refers to nodes by it (core.md "Node model"). It is stable only
  within the same definition, so matching nodes before and after a structural
  edit (the identity problem of item 3) is still open.
- **Halting a forced node safely.** A node whose `Running` was forced is halted
  through its real `halt()`, which may run user code that touches hardware
  (`onHalted`, a worker cancel). Needs a non-virtual halt entry point (like
  `executeTick` / `tick`) or a halt hook - an API change once users override
  `halt()`, so better decided before 1.0.
- **Blackboard writes.** A forced leaf skips its output writes, so later reads
  diverge; the blackboard cannot enumerate its keys for a snapshot. Options: a
  blackboard write tap (also serves the entry-stamp idea in item 6) or per-scope
  enumeration.
- **Per-tick seams.** A passive recorder cannot see where a tick begins or ends
  (no event for a tick without status changes). Options: `onTickBegin` /
  `onTickEnd` observer callbacks. (`Tree::tickIndex()` is now defined in
  core.md "Status-change observation".) The protocol v1 producer drives root
  ticks through itself, so it can build per-tick messages without this seam; it
  is still needed to attach a recorder to an embedding where the host drives
  ticks without going through the producer.

Open: which of these belong in the core now (they shape the log format) and
which in the runner. Prerequisite for the record/replay work.

---

## 9. Infinite `Repeat` over a synchronous child never yields (constraint; low priority)

`Repeat` with `num_cycles` `-1` loops inside one tick while the child keeps
succeeding synchronously (core "Built-in node return rules"): a synchronous
child that always returns `Success` therefore never returns from `tick()`. The
loop yields only when the child returns `Running`. This is inherent to the
"repeat within one tick" rule and matches BT.CPP; it is a usage constraint, not
a defect - an infinite `Repeat` is meant to wrap an action that is `Running`
most of the time. Options if it ever bites: a per-tick cycle cap, or a `Running`
yield after N synchronous cycles. Recorded as a constraint only.


---

## 10. Protocol producer v1: synchronous log sink and no resume (constraint)

The protocol v1 producer component is a single-sink model that writes one
complete stream. Two constraints were left on purpose.

- **Synchronous log sink.** The JSON Lines file sink writes and flushes every
  message synchronously on the tree thread. By itself it does not satisfy the
  spec's "the producer does not delay the tick" (protocol.en.md "Ordering and
  delivery"), so a host whose tick period cannot absorb a local file write
  must put a queue (a worker-thread sink) between the producer and the file.
  The queued sink is designed together with the runner (which also owns
  multiple consumers, dropping and resync).
- **No rotation and no resume after a write failure.** Run numbers live in
  the producer object, and a producer can only attach to a tree that has not
  ticked yet (so that the first `tree` obeys the spec rule "tick 0, no
  `continues`"). Continuing an in-progress run of the same instance in a new
  file (the spec's rotation / restart rules) is therefore not possible with
  the v1 producer. If needed, add a sink switch to the producer (send `hello`
  plus a current-state `tree` to the new sink while keeping run/continues).

---

## Promotion rule

When an item (a) has a decided direction and (b) a clear implementation scope,
remove it from here and move it to the roadmap in [`prd.md`](requirements/prd.en.md) or to the
relevant component spec.

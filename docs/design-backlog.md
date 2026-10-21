# Design backlog (undecided items)

A place to keep **candidate features and open questions whose design is not yet
settled**.

- Once a direction and implementation scope become clear enough, remove the item
  from here and promote it to the roadmap in [`prd.md`](prd.md) or to the
  relevant component spec.
- Roadmap items with a decided direction live in [`prd.md`](prd.md); settled
  decisions live in [`decisions.md`](decisions.md) (e.g. replay, fault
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
- Virtual time: how to treat time-based nodes like `Timeout` during pause/step
  (freeze / advance manually).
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
- Subtree data-flow validation - needs the subtree feature first.
- Infinite retry patterns (`-1`, etc.) warning; missing failure handling
  warning (heuristic).

**Architecture**: `analyze(NodeDef tree, node registry) -> diagnostics`. A pure
function; no instantiation or ticking required. Wired into both CI and the web
editor (inline warnings).

**Limits (honest)**: because the blackboard is dynamically typed (`std::any` +
string keys), static type checking is only as precise as the manifest
declarations. Keys computed at runtime and truly infinite loops (the halting
problem) can only be handled with patterns/heuristics.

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

## Promotion rule

When an item (a) has a decided direction and (b) a clear implementation scope,
remove it from here and move it to the roadmap in [`prd.md`](prd.md) or to the
relevant component spec.

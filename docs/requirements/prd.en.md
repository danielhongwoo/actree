# Product requirements (PRD)

*This is the English translation of the Korean original [prd.md](prd.md). On any divergence the Korean wins.*

<!-- status: written -->

Requirements-layer document. It describes what this product provides and why,
plus the roadmap. It does not cover detailed design or implementation.

## Background and problem

Build a self-implemented behavior tree engine, and around it a system with
tools to author, run, and observe trees.

- Starting point: frustration with the unclear structure of existing BT
  libraries (especially coroutine-based async actions).
- Direction: a simple engine with a single, unified way of handling async
  actions, plus web-based tooling.

## Core capabilities (requirements)

- **FSM replacement**: use behavior trees to replace finite state machines,
  giving an **extensible and easily reusable task system**.
- **Declarative definition**: define a BT in **JSON**.
- **Reusable subtrees**: define a tree once and reference it from others, with
  scoped data flow (isolation by default; only explicitly remapped keys cross
  the boundary).
- **Observability and debugging**: support **logging, profiling, record/replay,
  and debug (pause/resume, variable inspection)**.
- **Web-based tooling**: provide visualization and editing in a **web browser**
  (instead of a paid desktop tool). Cross-platform, no install.
- **Remote editing**: edit a running tree **remotely and apply the change**.
  Applying does not restart the process but **restarts the BT** (running
  runtime state is not preserved). Live editing of values/parameters without a
  restart is a goal. (See the decision log.)
- **Simplicity**: a tick-based async model (no coroutines) with an optional
  thread-backed node for blocking calls, and a near dependency-free core (only a
  small vendored JSON parser; see the decision log). The core
  tick loop is single-threaded.

## Non-goals (for now)

- Low-level real-time control loops (motor control, etc.) are out of scope. The
  BT is used only at the higher-level decision layer.

## Roadmap

- **Core engine**: nodes, status, blackboard, factory, tick execution.
- **Web monitor**: stream node status transitions to the browser in real time,
  plus post-hoc replay (timeline).
- **Remote editing**: edit the tree in the browser and hot-reload at runtime.
- **Validation/debug tools**: fault injection (force a specific node to fail to
  validate error handling), static analysis (lint a tree without running it),
  and an interactive debugger.

Settled choices live in the decision log; candidates not yet settled are
managed in the undecided list.

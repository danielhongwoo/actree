# spec: runner (execution host)

*This is the English translation of the Korean original [runner.md](runner.md). On any divergence the Korean wins.*

<!-- status: scaffold (draft). Focused on purpose, scope, and open questions. Detailed behavior to be written later. -->

## Purpose

The host process that loads a built BT, runs it (ticks), and exposes
**observation and control** to the outside (editor/monitor).

## Scope and non-goals

- **Scope**: loading a tree, driving the tick loop, logging status transitions,
  a live monitor stream, recording logs for replay, remote control
  (hot-reload), (later) an interactive debugger, fault injection.
- **Non-goals**: node logic (= core), UI rendering (= editor), message format
  definitions (= [protocol.en.md](protocol.en.md)).

## Core premises (core extensions needed)

- **Status-change callback/signal**: a hook that reports a node status
  transition as (tick index, uid, prev/new status), with the tick time read once
  per tick (core.md "Time"). The source for the monitor stream and the replay
  log.
- **Pre-tick override hook**: injects a value just before a tick to replace the
  actual tick. The common mechanism for breakpoints and fault injection.

## Normative behavior (to be written)

- Load: a single-document tree via `createTreeFromJson`; a tree split across
  files from its entry file via `createTreeFromFile` (which follows `include`).
  Both yield a `Tree`.
- Tick loop: periodic `tickOnce()`; emit each transition as a log/stream.
- Hot-reload: on receiving new JSON, data-driven rebuild (rebuild from the
  registered node palette). Keep the process but **restart the tree** (no
  in-progress state preserved). Editing values/parameters aims to apply without
  a restart. The `.so` approach is optional.
- (TBD) the debugger control gate, and where fault injection is applied.

## Interface

- External communication follows [protocol.en.md](protocol.en.md) (WebSocket, etc.).

## Open questions

- Choosing a C++ web server/socket library (uWebSockets, etc.)
- The log format (JSON Lines, etc.) and retention/rotation policy
- Hot-reload safety (handling in-progress state when swapping a tree)
- Interactive debugger (incl. the time policy while paused; the clock mechanism
  is in core.md "Time") / fault injection design -
  [../design-backlog.en.md](../design-backlog.en.md)
- Single session vs multiple observers, and control authority

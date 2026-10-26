# spec: protocol (runner <-> editor) [contract]

*This is the English translation of the Korean original [protocol.md](protocol.md). On any divergence the Korean wins.*

<!-- status: scaffold (draft). Focused on purpose, scope, and open questions. -->

## Purpose

The **message and log format contract** between the execution host (runner) and
the web editor/monitor (editor). This contract lets the two components evolve
independently.

## Scope and non-goals

- **Scope**: monitoring events (status transitions), the log format (for
  replay), control commands (hot-reload, debug, fault injection).
- **Non-goals**: UI behavior (= editor), execution logic (= runner).

## Message classes (to be written)

- **Monitoring (runner -> editor)**: status-transition events. Minimum fields
  (proposed): tick index, node uid, prev status, new status; the tick time is
  carried once per tick (open: its serialized form, see core.md "Time").
- **Log**: record status transitions to a file (proposed: JSON Lines, one
  transition per line). Shares the same data as the live stream, for replay.
- **Control (editor -> runner)**: hot-reload (new tree JSON), debug
  (pause/resume/step/breakpoint), fault injection (target + trigger + injected
  result).

## Open questions

- Transport (assume WebSocket) and encoding (JSON)
- Message schema and versioning (compatibility management)
- The initial snapshot (delivering the current tree structure/state on connect)
- Authority/authentication for control commands
- The concrete schema of debug/fault-injection commands -
  [../design-backlog.en.md](../design-backlog.en.md)

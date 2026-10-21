# spec: editor (web editor)

> Status: scaffold (draft). Focused on purpose, scope, and open questions.
> Detailed behavior to be written later.

## Purpose

A browser UI to **author/visualize/monitor/debug** a BT. It runs cross-platform
with no install, a self-built tool that replaces the paid desktop tool (Groot2).

## Scope and non-goals

- **Scope**: tree graph editing (add/connect/delete nodes), editing ports and
  blackboard keys, a live monitor view (node status shown by color), a replay
  timeline (scrub/rewind), debug controls (pause/step/breakpoint/fault
  injection), inline display of analyzer warnings.
- **Non-goals**: running the tree (= runner), engine logic (= core).

## Core concepts / data

- Editing results are saved/transmitted as the JSON in
  [tree-format.md](tree-format.md).
- The node palette and port autocomplete depend on the **node manifest** (see
  tree-format).
- Live integration with the runner follows [protocol.md](protocol.md).

## Normative behavior (to be written)

- Offline editing (save/load to a file) and attach editing (connect to a runner
  for live monitor/hot-reload) modes.
- The monitor/replay/debug views share the same status-transition data.

## Open questions

- Choosing the frontend stack (TS + a graph library, etc.)
- The boundary and transition between offline editing and attach editing
- The scope of manifest-based autocomplete/validation
- Mapping the debug UI to the runner control commands -
  [../design-backlog.md](../design-backlog.md)

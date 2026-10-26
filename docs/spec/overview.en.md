# spec: overview

*This is the English translation of the Korean original [overview.md](overview.md). On any divergence the Korean wins.*

<!-- status: written -->

## Purpose

A collection that holds the specs of the actree-based behavior tree system,
**split by component**. The goal is to fix each component's contract and
behavior before spreading out into implementation.

## Split criteria

- Split primarily along the **component axis** (matching the actual codebase
  boundaries): the execution engine (core), the execution host (runner), the
  web editor (editor), the static analyzer (analyzer).
- The **contracts (interfaces)** that connect components are pulled out
  separately: the BT definition format and the runner-editor protocol. This is
  to agree on integration points first.
- Each doc describes **its own** purpose/scope/status. This overview does not
  enumerate the detailed docs or track their status.

## Component relationships

```mermaid
flowchart TD
    editor -- "author JSON tree" --> format[BT definition format]
    format --> core
    runner -- "load/tick" --> core
    runner -- "status transitions/logs" --> protocol
    protocol --> editor
    editor -- "control commands (pause/step/fault)" --> protocol
    analyzer -- "check" --> format
```

## Scope and non-goals

- Each component doc defines its own scope and contract.
- Non-goals (for now): XML input, scripting/pre-post-conditions.

## Common doc template

Each spec doc has these sections: Purpose / Scope and non-goals / Core concepts
/ Normative behavior / Interface / Open questions. It marks its own status near
the top of the body.

# spec: analyzer (static analyzer)

*This is the English translation of the Korean original [analyzer.md](analyzer.md). On any divergence the Korean wins.*

<!-- status: scaffold (draft, node manifest is a prerequisite). Focused on purpose, scope, and open questions. -->

## Purpose

A linter that **checks a declarative BT (JSON) without running it** to detect
problems early. Wired into CI and the web editor (inline warnings).

## Scope and non-goals

- **Scope**: the checks below and their severity classification.
- **Non-goals**: runtime behavior validation (= runner), general type inference
  (only within the manifest declarations).

## Checks (severity error/warning)

- Undefined node type (error) - possible even without a manifest
- Port existence/type mismatch (error) - needs a manifest
- Blackboard def-use: a key read but never written = uninitialized (error); a
  key written but never read = unused (warning) - needs a manifest
- Data-flow validation across subtree boundaries (`remap`) (error) - needs a
  manifest
- Infinite retry patterns (`-1`, etc.) (warning, heuristic)
- Missing failure handling (FAILURE propagates to the root without a Fallback)
  (warning, heuristic)

## Architecture

- A pure function: `analyze(TreeSet definition, node registry/manifest) ->
  diagnostics`.
- No instantiation or ticking required. Takes an already-parsed tree
  definition as input (`TreeSet`: the entry tree and the named trees, core.md
  "factory and tree").

## Limits

- Because blackboard keys are string-addressed and resolved at runtime, type
  checking is only as precise as the manifest declarations.
- Keys computed at runtime and truly infinite loops (the halting problem) can
  only be detected with patterns/heuristics.

## Prerequisite

- The node manifest ([tree-format.en.md](tree-format.en.md)).

## Open questions

- Severity customization (per-project rules on/off)
- Diagnostic output format (text for CI vs structured JSON for the editor)
- Detailed design - [../design-backlog.en.md](../design-backlog.en.md)

# spec: tree-format (BT definition format) [contract]

> Status: written

## Purpose

The **data format contract** for declaring a BT. It is shared by core (parsing),
editor (authoring), runner (loading), and analyzer (checking). Fixing this
format lets the four components evolve independently.

## Scope and non-goals

- **Scope**: the JSON tree representation, port/blackboard reference notation,
  the subtree representation (named trees, the `SubTree` node, boundary
  remapping), and (proposed) the node manifest.
- **Non-goals**: XML input (none currently), scripting.

## JSON schema

A node is a JSON object with the following fields.

| Field | Required | Description |
|---|---|---|
| `type` | yes | registration ID (a built-in ID or a user-registered ID) |
| `name` | no | instance name (defaults to `type`) |
| `ports` | no | port name -> value (string/number/boolean, kept internally as a string) |
| `children` | no | array of child nodes |

- The top level is either `{"root": <node>}` or a `<node>` object itself. For
  reusable/named trees see "Subtrees" below, where `root` may instead name a
  tree defined in a top-level `trees` object.
- Child count follows the category rules (Control >= 1, Decorator = 1,
  Leaf = 0). A violation makes tree creation return an error Result.
- A `{key}` port value is a blackboard reference (remapping). Everything else is
  a literal.

```json
{
  "root": {
    "type": "Sequence",
    "children": [
      { "type": "SaySomething", "ports": { "message": "hi" } },
      { "type": "RetryUntilSuccessful", "ports": { "num_attempts": 3 },
        "children": [ { "type": "ApproachObject" } ] }
    ]
  }
}
```

The format is standard JSON: object/array/string/number/boolean/null and the
usual escapes (`\n \t \" \\ \uXXXX`).

### Built-in node ports

The normative behavior of these nodes is in [core.md](core.md); this fixes only
their JSON shape.

- `IfThenElse`: a control node with 2 children (condition, then) or 3 (condition,
  then, else). No special ports.

```json
{ "type": "IfThenElse", "children": [
  { "type": "IsDoorOpen" },
  { "type": "WalkThrough" },
  { "type": "OpenDoor" }
] }
```

- `WhileDoElse`: same JSON shape as `IfThenElse` - a control node with 2 children
  (condition, do) or 3 (condition, do, else), no special ports. It differs only
  in behavior (reactive: the condition is re-evaluated every tick); see core.md.

```json
{ "type": "WhileDoElse", "children": [
  { "type": "IsEnemyVisible" },
  { "type": "Engage" },
  { "type": "Patrol" }
] }
```

- `Switch`: a control node with `N` case branches plus a final default branch
  (`children` length `N + 1`, so `N` is fixed by the child count). Port
  `variable` is the value to match; ports `case_1 .. case_N` give the case values
  for children `0 .. N-1`. The last child is always the default (it has no
  `case_i`); it runs when `variable` matches no case.

```json
{ "type": "Switch",
  "ports": { "variable": "{color}", "case_1": "red", "case_2": "green" },
  "children": [
    { "type": "HandleRed" },
    { "type": "HandleGreen" },
    { "type": "HandleDefault" }
  ] }
```

- `TryCatch`: a control node with 2 or more children - children `0 .. N-2` are
  the try body and the last child is the catch. No special ports.

```json
{ "type": "TryCatch", "children": [
  { "type": "RiskyStep" },
  { "type": "DependentStep" },
  { "type": "Cleanup" }
] }
```

- `SetBlackboard`: a leaf action. Port `output_key` names the entry to write;
  `value` is the literal to store, or a `{src}` reference to copy.

```json
{ "type": "SetBlackboard", "ports": { "output_key": "answer", "value": "42" } }
```

## Subtrees

A subtree is a tree reused inside another tree. The core semantics (child scope,
isolation by default, bidirectional binding, static expansion, recursion as a
build error) are normative in [core.md](core.md) "Subtrees" and "Scope"; this
section fixes only the JSON representation.

### Named trees

To reuse trees, give them names in a top-level `trees` object and point `root`
at one by name:

```json
{
  "root": "Main",
  "trees": {
    "Main": {
      "type": "Sequence",
      "children": [
        { "type": "FindBall" },
        { "type": "SubTree", "id": "Grasp", "remap": { "target": "{ball}" } }
      ]
    },
    "Grasp": {
      "type": "Sequence",
      "children": [
        { "type": "Approach", "ports": { "to": "{target}" } },
        { "type": "CloseGripper" }
      ]
    }
  }
}
```

- When `trees` is present, `root` MUST be a string naming an entry in `trees`.
- The single-tree forms (`{"root": <node>}` and a bare `<node>`) remain valid and
  describe one anonymous tree with only the root scope; they need no `trees`.
- Tree names are unique within a document. A `SubTree` referencing an unknown
  name - including any `SubTree` used in a single-tree form where no `trees`
  object exists - or a cycle among `trees` (a tree reaching itself directly or
  transitively), makes tree creation return an error Result (see core.md).

### The `SubTree` node

A `SubTree` node expands a named tree in place and creates a child scope for it.

| Field | Required | Description |
|---|---|---|
| `type` | yes | the literal `"SubTree"` |
| `id` | yes | the name of a tree in `trees` to expand |
| `name` | no | instance name (defaults to `id`) |
| `remap` | no | boundary remapping: subtree key -> value |
| `children` | - | not allowed; a `SubTree` has no explicit children |

### Boundary remapping (`remap`)

`remap` maps a key as seen **inside** the subtree to what it binds to **outside**
(in the parent scope):

- `"inner": "{outer}"` binds the subtree's `inner` key to the parent-scope key
  `outer`, bidirectionally (reads and writes of `inner` go to `outer`). This is
  the same `{...}` reference notation used for ports.
- `"inner": "literal"` feeds a read-only literal in as `inner`. It is resolved
  like a port literal (the string is converted per the reading node's type), so
  a `setOutput` to `inner` does not propagate outward and returns `false`.
- A subtree key that is not listed in `remap` is private to the subtree scope
  (isolation by default). An absent `remap` and an empty `remap: {}` are
  equivalent: full isolation. A `remap` entry for a key never referenced inside
  the subtree is accepted (a dead mapping is not an error).

Inside the subtree, nodes refer to these keys with the normal `{inner}` port
notation; resolution follows the Scope rules in core.md.

## Node manifest (proposed, not settled)

The node manifest is a declaration in which each node type declares its own
ports. It is a foundational feature that together enables static analysis, web
editor autocomplete/validation, and automatic documentation generation (see
BT.CPP `providedPorts()`).

- Port attributes (proposed): name, direction (input/output/inout), type,
  required flag, default value, description.
- Undecided: where it is declared (in C++ via `providedPorts()` vs an external
  JSON), how types are notated, the format the analyzer/editor read.
- Must accommodate **variadic port sets**: `Switch` uses `case_1 .. case_N`
  where `N` depends on the child count, so a fixed port list cannot express it.

## Simplification (on hold)

Additive shorthand candidates that do not break the current schema:

- A leaf node with no ports as a string: `"OpenFridge"` (= `{ "type":
  "OpenFridge" }`)
- Inline ports: reserve `type`/`name`/`children` and interpret the remaining
  keys as ports (dropping the `ports` wrapper)

These are additive changes that do not break the current schema.

## Open questions

- Whether to introduce the node manifest, and its format
- Whether to adopt the simplified schema
- Subtree convenience features (deferred, additive): same-name auto-forwarding
  (autoremap) and an explicit root/global scope reference such as `{@key}`. The
  isolation-by-default baseline itself is already decided (see core.md).
- Whether to provide BT.CPP XML-compatible import

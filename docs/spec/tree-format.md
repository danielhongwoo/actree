# spec: tree-format (BT definition format) [contract]

> Status: written

## Purpose

The **data format contract** for declaring a BT. It is shared by core (parsing),
editor (authoring), runner (loading), and analyzer (checking). Fixing this
format lets the four components evolve independently.

## Scope and non-goals

- **Scope**: the JSON tree representation, port/blackboard reference notation,
  and (proposed) the node manifest.
- **Non-goals**: XML input (none currently), subtree representation (undecided),
  scripting.

## JSON schema

A node is a JSON object with the following fields.

| Field | Required | Description |
|---|---|---|
| `type` | yes | registration ID (a built-in ID or a user-registered ID) |
| `name` | no | instance name (defaults to `type`) |
| `ports` | no | port name -> value (string/number/boolean, kept internally as a string) |
| `children` | no | array of child nodes |

- The top level is either `{"root": <node>}` or a `<node>` object itself.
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

The parser is provided with no external dependencies. It supports
object/array/string/number/boolean/null and the `\n \t \" \\ \uXXXX` escapes.

## Node manifest (proposed, not settled)

A manifest in which each node type declares its own ports. A foundational
feature that together enables static analysis, web editor autocomplete/
validation, and automatic documentation generation (see BT.CPP
`providedPorts()`).

- Port attributes (proposed): name, direction (input/output/inout), type,
  required flag, default value, description.
- Undecided: where it is declared (in C++ via `providedPorts()` vs an external
  JSON), how types are notated, the format the analyzer/editor read.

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
- Subtree representation (including port remapping)
- Whether to provide BT.CPP XML-compatible import

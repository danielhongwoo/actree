# spec: tree-format (BT definition format) [contract]

*This is the English translation of the Korean original [tree-format.md](tree-format.md). On any divergence the Korean wins.*

<!-- status: written -->

## Purpose

The **data format contract** for declaring a BT. It is shared by core (parsing),
editor (authoring), runner (loading), and analyzer (checking). Fixing this
format lets the four components evolve independently.

## Scope and non-goals

- **Scope**: the JSON tree representation, port/blackboard reference notation,
  the subtree representation (named trees, the `SubTree` node, boundary
  remapping), multi-document composition (`include`), and (proposed) the node
  manifest.
- **Non-goals**: XML input (none currently), scripting.

## JSON schema

A node is a JSON object with the following fields.

| Field | Required | Description |
|---|---|---|
| `type` | yes | registration ID (a built-in ID or a user-registered ID) |
| `name` | no | instance name (defaults to `type`) |
| `ports` | no | port name -> value (string/number/boolean, kept as a string) |
| `children` | no | array of child nodes |

- The top level is either `{"root": <node>}` or a `<node>` object itself. A
  top-level object that has any of `root`, `trees`, `include` is read as a
  document; one that has none of them is itself read as a node. For
  reusable/named trees see "Subtrees" below, where `root` may instead name a
  tree defined in a top-level `trees` object.
- Child count follows the category rules (Control >= 1, Decorator = 1,
  Leaf = 0). A violation makes tree creation return an error Result.
- A `{key}` port value is a blackboard reference (remapping). Everything else is
  a literal.
- A port value is kept as a string: a string as is, a boolean as `true` or
  `false`, and a number in the notation written in the document (`3` is `3`,
  `0.10` is `0.10`, `1e-7` is `1e-7`). A number MUST NOT be kept in a different
  notation, so the value loses no precision. The same rule applies to the
  values of `remap`. The range of a number is not checked at build time: the
  node that reads the string decides when it converts the value to the port's
  type (core.md "blackboard and port").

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

### Strict documents

A document is checked strictly. No field is silently ignored. If a document
matches any of the cases below, every entry point that reads document text
(tree creation and definition parsing; core.md "factory and tree") MUST return
an error Result. The same applies to a document reached through `include` (see
Includes).

- **A top level that is not an object.** The top-level value of a document must
  be an object.
- **A missing required field.** A node must have `type`, and a `SubTree` node
  must also have `id`. So `{}` is an error too (it is read as a node without
  `type`).
- **Nesting that is too deep.** Node nesting (`children`) within one tree that
  exceeds the maximum tree depth (core.md "Subtrees") is an error, even when
  that tree is not built.
- **An undefined field.** Each object may have only the fields this spec defines
  for its place. The top level of a document allows only `root`, `trees`,
  `include`; a node other than `SubTree` allows only `type`, `name`, `ports`,
  `children`; a `SubTree` node allows only `type`, `id`, `name`, `remap`. So
  `ports` and `children` on a `SubTree` node, and `id` and `remap` on any other
  node, are errors as well. The check is on the presence of the field, so an
  empty value (`"remap": {}`) is still an error.
- **A field of the wrong type.** `type`, `name`, `id` must be strings. `ports`
  and `remap` must be objects whose values are string/number/boolean,
  `children` an array of nodes, `trees` an object of tree name -> node,
  `include` an array of strings, and `root` a string or a node.
- **A duplicate key.** The same key appearing twice in one object is an error.
  This applies to the document top level, a node, `ports`, `remap`, and `trees`
  (a later value never silently overrides an earlier one). Keys are compared as
  the strings they are after escapes are decoded.

### Built-in node ports

The normative behavior of these nodes is in [core.en.md](core.en.md); this fixes only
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

- `SetBlackboard`: a Leaf action. Port `output_key` names the entry to write;
  `value` is the literal to store, or a `{src}` reference to copy. Both ports
  are required: a missing one fails at tick (see core.md).

```json
{ "type": "SetBlackboard", "ports": { "output_key": "answer", "value": "42" } }
```

## Subtrees

A subtree is a tree reused inside another tree. The core semantics (child scope,
isolation by default, bidirectional binding, static expansion, recursion as a
build error) are normative in [core.en.md](core.en.md) "Subtrees" and "Scope"; this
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

- When `root` is a string, it names a tree: in a self-contained document, an
  entry in its `trees`; with `include`, any tree in the merged set (see
  Includes). Whether `root` is required depends on the document's role: the entry
  document (the one built directly) MUST declare `root`, while a document reached
  only through `include` MAY omit it (see Includes).
- The single-tree forms (`{"root": <node>}` and a bare `<node>`) remain valid and
  describe one anonymous tree with only the root scope; they need no `trees`.
- Tree names are unique within a document (and, with `include`, across the merged
  set - see Includes). A `SubTree` referencing an unknown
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
| `ports` | - | not allowed; data crossing the boundary is given through `remap` |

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

## Includes (multi-document trees)

A large tree set can be split across several JSON documents and composed at
load. An optional top-level `include` field lists other documents whose named
trees are merged into this document's tree namespace. This section fixes the
JSON representation and the composition rules; the C++ loading interface (the
loader abstraction and the filesystem convenience) is in [core.en.md](core.en.md)
"factory and tree". Composition happens entirely at tree build: `include`
affects only which named trees are available to expand, and has no effect on
tick-time behavior, scope rules, or the status state machine.

```json
{
  "include": ["grasp.json", "nav/navigation.json"],
  "root": "Main",
  "trees": {
    "Main": { "type": "Sequence", "children": [
      { "type": "SubTree", "id": "Grasp", "remap": { "target": "{ball}" } },
      { "type": "SubTree", "id": "Navigate" }
    ] }
  }
}
```

```json
// grasp.json - a library document: only `trees`, no `root`
{ "trees": { "Grasp": { "type": "Sequence", "children": [ ... ] } } }
```

- `include` is valid only at the document top level (alongside `root`/`trees`),
  never inside a node. Its value is an array of reference strings; `"include":
  []` references nothing and is equivalent to a document (in the document form)
  without `include`.
- A reference's interpretation belongs to the loader: for the default filesystem
  loader it is a path resolved **relative to the referring document**; another
  loader (an in-memory or network source, e.g. the web editor) may interpret it
  differently. The format does not mandate the filesystem. The loader also
  assigns each resolved document a stable **identity**, used for the merge and
  cycle rules below; the resolver contract that defines it is in core.md
  "factory and tree".
- **Merge into one flat namespace.** The named `trees` of every reachable
  document - the entry document plus everything reached transitively through
  `include` - are merged into one namespace keyed by tree name. A string `root`
  and every `SubTree` `id` resolve against this merged set, so a `SubTree` in one
  document may reference a tree defined in another. The namespace is flat and
  global: there is no per-document prefix or qualified name (no `lib::Grasp`), so
  a cross-document name clash is resolved by renaming (hence the duplicate-name
  error below). A `SubTree` `id` resolves against the whole merged set, not
  relative to the document the `SubTree` sits in - only `include` references are
  referrer-relative. `include` composes with both top-level forms: the
  named-trees form (string `root`) and the single-tree form (an inline node
  `root` whose `SubTree` nodes reference merged names). The merge and the
  duplicate-name and cycle checks apply to the full `include`-reachable document
  set, regardless of which tree `root` selects: an error in an included document
  that the selected `root` never references is still a build error.
- **The entry document selects the root.** The document built directly is the
  entry document; it MUST declare a `root`, and an entry document with no `root`
  makes tree creation return an error Result. A document reached only through
  `include` contributes only its named `trees`; it MAY omit `root`, and any
  `root` it declares is ignored. A reached document that defines no named `trees`
  (for example one in single-tree form) contributes no names; this is accepted (a
  no-op include), not an error. An ignored `root` and a reached document in
  single-tree form are still subject to the checks of "Strict documents" (the
  whole document is checked). They are not built, however, so the build-time
  checks (an unregistered `type`, child count, an unknown tree name) do not
  apply to them.
- **Duplicate names are an error.** A tree name defined by two documents with
  distinct identities makes tree creation return an error Result (no silent
  override) - the same uniqueness rule as within one document, applied to the
  merged set. Because documents are keyed by identity, the **same** document
  reached along more than one include path (a diamond: entry includes B and C,
  and both include D) is merged once and is not a duplicate.
- **Includes may be transitive; cycles are an error.** An included document may
  itself declare `include`. A cycle in the include graph (a document reaching
  itself directly or transitively, compared by identity, including a direct
  self-include), or a reference the loader cannot supply, makes tree creation
  return an error Result. An include cycle (between documents) is distinct from a
  subtree-reference cycle (between trees); both are build-time errors. The depth
  bound and the cycle/unknown-name checks of core.md "Subtrees" apply to the
  fully merged, fully expanded node graph, regardless of how the trees are
  distributed across documents. The include chain itself is bounded by the same
  depth limit: the number of documents on one include path (the entry document
  is depth 1; each nested `include` adds 1) may not exceed the maximum tree
  depth, so a resolver that keeps producing new documents cannot recurse without
  bound; exceeding it makes tree creation return an error Result.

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
- Inline ports: reserve the node field names (`type`, `name`, `children`,
  `ports`, `id`, `remap`) and interpret the remaining keys as ports (dropping
  the `ports` wrapper). Such keys are errors today ("Strict documents"), so the
  meaning of an existing valid document does not change.

## Open questions

- Whether to introduce the node manifest, and its format
- Whether to adopt the simplified schema
- Subtree convenience features (deferred, additive): same-name auto-forwarding
  (autoremap) and an explicit root/global scope reference such as `{@key}`. The
  isolation-by-default baseline itself is already decided (see core.md).
- Whether to relax the filesystem resolver's path-traversal confinement (core.md
  "factory and tree" defines it as confinement to the entry document's directory
  subtree), e.g. to allow absolute references or a shared library directory above
  the entry document. Non-filesystem loaders are unaffected.

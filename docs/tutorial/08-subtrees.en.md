# Chapter 8 - Reusing trees: subtrees

*This is the English translation of the Korean original [08-subtrees.md](08-subtrees.md). On any divergence the Korean wins.*

Goal: give trees names, use one tree inside another, and control exactly which
data crosses the boundary between them.

## Named trees

So far every document held one tree under `"root"`. A document can instead hold
several **named trees** in a `trees` object, with `root` naming the one to
start from:

```json
{
  "root": "Main",
  "trees": {
    "Main":  { ... },
    "Fetch": { ... }
  }
}
```

Inside any tree, the built-in **`SubTree`** node inserts a named tree at that
spot:

```json
{ "type": "SubTree", "id": "Fetch" }
```

`id` is the name of the tree to insert. A subtree is expanded when the tree is
built; at tick time the `SubTree` node is only a thin passthrough, and the same
named tree can be used in many places. A `SubTree` returns whatever its tree returns.

Building fails (an error `Result`) if a `SubTree` names a tree that does not
exist, or if trees use each other in a cycle (a tree that contains itself,
directly or through others).

## Each subtree gets its own scope

A subtree is meant to be reusable, so it must not accidentally overwrite the
data of whatever tree uses it. Each `SubTree` therefore gets its **own
blackboard scope**: a key written inside the subtree is **private** to that
subtree by default and invisible to the parent.

Data crosses the boundary only where you say so, with `remap` on the `SubTree`
node. `remap` maps a key **inside** the subtree to what it means **outside**:

| `remap` entry | Meaning |
|---|---|
| `"item": "{cup}"` | the subtree's `item` **is** the parent's `cup`: reads and writes go through, in both directions |
| `"item": "blue plate"` | the subtree's `item` is the read-only literal `"blue plate"` |
| key not listed | private to the subtree |

## The program

`Fetch` is a reusable tree: it announces its `item` and reports what it
fetched in `report`. It also writes a private note to `scratch`. `Main` uses it
twice with different inputs.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("<unset>") << "\n";
    return Status::Success;
  });

  const char* json = R"({
    "root": "Main",
    "trees": {
      "Main": {
        "type": "Sequence",
        "children": [
          { "type": "SetBlackboard", "ports": { "output_key": "cup", "value": "red cup" } },
          { "type": "SubTree", "id": "Fetch", "name": "fetch-cup",
            "remap": { "item": "{cup}", "report": "{last_fetched}" } },
          { "type": "SubTree", "id": "Fetch", "name": "fetch-plate",
            "remap": { "item": "blue plate", "report": "{last_fetched}" } },
          { "type": "Say", "ports": { "message": "{last_fetched}" } },
          { "type": "Say", "ports": { "message": "{scratch}" } }
        ]
      },
      "Fetch": {
        "type": "Sequence",
        "children": [
          { "type": "SetBlackboard", "ports": { "output_key": "scratch", "value": "private note" } },
          { "type": "Say", "ports": { "message": "{item}" } },
          { "type": "SetBlackboard", "ports": { "output_key": "report", "value": "{item}" } }
        ]
      }
    }
  })";

  Result<Tree> built = factory.createTreeFromJson(json);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Status result = built.value().tickOnce();
  std::cout << "result: " << toString(result) << "\n";
  return 0;
}
```

Output:

```
  [Say] red cup
  [Say] blue plate
  [Say] blue plate
  [Say] <unset>
result: SUCCESS
```

## Reading the output

1. `fetch-cup` maps `item` to the parent's `{cup}`, so `{item}` inside reads
   `"red cup"`.
2. `fetch-plate` maps `item` to a literal, so `{item}` reads `"blue plate"`.
3. Both map `report` to the parent's `{last_fetched}`, so the write inside the
   subtree lands in the parent. The second write wins: `"blue plate"`.
4. `scratch` is not remapped. Each `Fetch` instance wrote it in its **own**
   scope, so the parent's `{scratch}` does not exist and `Say` prints its
   default `<unset>`.

Two instances of the same named tree are completely independent: separate node
objects, separate private scopes.

## Guidelines

- Treat a named tree like a function: its remapped keys are its parameters and
  results, its private keys are local variables.
- Remap only what the subtree needs. Isolation by default prevents two subtrees
  from clashing over a common key name such as `target` or `result`.
- A literal remap is read-only: a node inside that tries to write the key gets
  `false` from `setOutput` (and `SetBlackboard` fails).
- The scope rules apply to keys reached through ports. The C++ side
  (`tree.blackboard()`, or the blackboard you passed in) is the root tree's
  scope.

[examples/subtree.cpp](../../examples/subtree.cpp) shows the same mechanism.

## Try it

- Remove `"report": "{last_fetched}"` from `fetch-plate`. What does the first
  `Say` after the subtrees print?
- Add `"scratch": "{scratch}"` to one `remap`. What changes?
- Add `{ "type": "SubTree", "id": "Fetch" }` inside `Fetch` and read the build
  error.

Previous: [Chapter 7](07-decorators.en.md) -
Next: [Chapter 9 - Splitting a tree across files](09-multiple-files.en.md) -
[Tutorial index](README.en.md)

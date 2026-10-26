# Chapter 2 - Control flow: Sequence and Fallback

*This is the English translation of the Korean original [02-control-flow.md](02-control-flow.md). On any divergence the Korean wins.*

Goal: combine several actions into a decision, and understand how a status
travels up the tree.

## Leaf nodes and Control nodes

In chapter 1 the tree had one node. Real trees have two kinds of nodes:

- **Leaf nodes** have no children. They do the actual work (**Action nodes**:
  "open the door") or answer a question (**Condition nodes**: "is the door
  open?"). You write these.
- **Control nodes** have one or more children. They do no work themselves; they
  decide **which child to tick next** based on what the previous child
  returned. actree provides these.

The two most important Control nodes are `Sequence` and `Fallback`.

## Sequence: "do all of these, in order"

`Sequence` ticks its children from left to right.

- A child returns `SUCCESS` -> move on to the next child.
- A child returns `FAILURE` -> stop and return `FAILURE` (the remaining children
  are not ticked).
- Every child returned `SUCCESS` -> return `SUCCESS`.

Think of it as a logical AND that stops at the first failure.

## Fallback: "try these, in order, until one works"

`Fallback` (also called Selector) is the mirror image.

- A child returns `FAILURE` -> try the next child.
- A child returns `SUCCESS` -> stop and return `SUCCESS`.
- Every child returned `FAILURE` -> return `FAILURE`.

Think of it as a logical OR that stops at the first success. The children are
listed in priority order: the preferred plan first, fallbacks after it.

(Both nodes also handle `RUNNING`: a child that is not done yet makes the
control node return `RUNNING`, and the next tick resumes at that same child.
Chapter 5 covers this.)

## The program

A robot wants to get into a room. Plan A: go through the door. Plan B: climb
through the window. Each plan is a `Sequence`; a `Fallback` chooses between
them.

```
Fallback
|-- Sequence "open-door-plan"
|   |-- walk-to-door
|   |-- open-door        (fails: the door is locked)
|   `-- walk-through
`-- Sequence "window-plan"
    |-- walk-to-window
    `-- climb-through
```

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;

  // A tiny palette of leaf nodes. Each prints its instance name.
  factory.registerSimpleAction("Succeed", [](TreeNode& self) {
    std::cout << "  " << self.name() << " -> SUCCESS\n";
    return Status::Success;
  });
  factory.registerSimpleAction("Fail", [](TreeNode& self) {
    std::cout << "  " << self.name() << " -> FAILURE\n";
    return Status::Failure;
  });

  const char* json = R"({
    "root": {
      "type": "Fallback",
      "children": [
        { "type": "Sequence", "name": "open-door-plan",
          "children": [
            { "type": "Succeed", "name": "walk-to-door" },
            { "type": "Fail",    "name": "open-door" },
            { "type": "Succeed", "name": "walk-through" }
          ] },
        { "type": "Sequence", "name": "window-plan",
          "children": [
            { "type": "Succeed", "name": "walk-to-window" },
            { "type": "Succeed", "name": "climb-through" }
          ] }
      ]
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
  walk-to-door -> SUCCESS
  open-door -> FAILURE
  walk-to-window -> SUCCESS
  climb-through -> SUCCESS
result: SUCCESS
```

## Reading the trace

1. The `Fallback` ticks its first child, `open-door-plan`.
2. That `Sequence` ticks `walk-to-door` (`SUCCESS`, continue) and then
   `open-door` (`FAILURE`). The sequence stops - `walk-through` is **never
   ticked** - and returns `FAILURE`.
3. The `Fallback` sees `FAILURE` and tries its next child, `window-plan`.
4. Both of its children succeed, so `window-plan` returns `SUCCESS`, and the
   `Fallback` returns `SUCCESS` too.

All of this happened inside **one** call to `tickOnce()`.

Two new JSON fields appeared:

| Field | Meaning |
|---|---|
| `name` | an instance name, useful in logs. Defaults to the `type`. |
| `children` | the child nodes, in order. |

## The node registration ID vs. the instance name

`"type": "Succeed"` picks **what kind of node** to create (the ID you
registered). `"name": "walk-to-door"` labels **this particular instance**. One
registered type can be used for many instances, each with its own name - that is
how a few lines of C++ produced five differently named nodes here.

## A variation: SequenceWithMemory

`Sequence` forgets its progress on failure: the next time it is ticked, it
starts again from the first child. `SequenceWithMemory` instead **resumes from
the child that failed**, without re-running the children that already
succeeded. Use it when re-doing the earlier steps would be wasteful or wrong.
See [examples/sequence_fallback.cpp](../../examples/sequence_fallback.cpp) for
both behaviors side by side.

## Try it

- Swap the order of the two plans. Which actions run now?
- Change `open-door` to `Succeed`. Which actions are skipped?
- Make every leaf `Fail`. What does the root return?

Previous: [Chapter 1](01-first-tree.en.md) -
Next: [Chapter 3 - Writing your own nodes](03-custom-nodes.en.md) -
[Tutorial index](README.en.md)

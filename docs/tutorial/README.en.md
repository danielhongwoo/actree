# Actree tutorial

*This is the English translation of the Korean original [README.md](README.md). On any divergence the Korean wins.*

A step-by-step guide to building behavior trees with actree. Each chapter
introduces one idea, shows a complete program you can compile and run, and
shows the output it prints. Read the chapters in order: later chapters assume
the earlier ones.

No prior behavior tree (BT) experience is needed. You should be comfortable
with basic C++ (classes, lambdas, `std::optional`). For a compact reference of
everything the library offers, see [features.en.md](../features.en.md); this
tutorial is the guided path through it.

## Chapters

| # | Chapter | You will learn |
|---|---|---|
| 1 | [Your first tree](01-first-tree.en.md) | build the library, register an action, load a tree from JSON, tick it, handle build errors |
| 2 | [Control flow: Sequence and Fallback](02-control-flow.en.md) | how statuses flow up the tree; "do all of these" vs "try these in order" |
| 3 | [Writing your own nodes](03-custom-nodes.en.md) | Action node and Condition node classes, input ports, literal values, custom port types |
| 4 | [Sharing data: the blackboard](04-blackboard.en.md) | output ports, `{key}` references, seeding and reading the blackboard from C++ |
| 5 | [Long-running actions](05-async-actions.en.md) | `RUNNING`, `StatefulActionNode`, the application tick loop, `halt()`, `ThreadedActionNode` |
| 6 | [Reacting to change and doing things at once](06-reactive-parallel.en.md) | reactive Control nodes, `Parallel`, `ParallelAll` |
| 7 | [Decorator nodes and error handling](07-decorators.en.md) | retry, repeat, invert, timeouts, `TryCatch` for guaranteed cleanup |
| 8 | [Reusing trees: subtrees](08-subtrees.en.md) | named trees, `SubTree`, scopes, `remap` |
| 9 | [Splitting a tree across files](09-multiple-files.en.md) | `include`, `createTreeFromFile`, custom document sources |
| 10 | [Trees in code, and watching them run](10-code-and-instrumentation.en.md) | `NodeDef`, observers, pre-tick hooks |

## How to run the chapter programs

Every chapter's program is a single `.cpp` file that uses only the public
header `actree/actree.h`. Build the library once from the repository root:

```sh
cmake -S . -B build && cmake --build build
```

Then compile a chapter program against it, for example:

```sh
c++ -std=c++17 -pthread -Iinclude first_tree.cpp build/libactree.a -o first_tree
./first_tree
```

Chapter 1 also shows how to use actree from your own CMake project.

The finished, concept-focused example apps under
[examples/](../../examples/README.md) are a good companion: most chapters point
to the example that shows the same idea.

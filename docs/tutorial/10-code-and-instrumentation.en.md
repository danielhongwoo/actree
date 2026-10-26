# Chapter 10 - Trees in code, and watching them run

*This is the English translation of the Korean original [10-code-and-instrumentation.md](10-code-and-instrumentation.md). On any divergence the Korean wins.*

Goal: build a tree without JSON, observe every status change while it runs,
and override a node's result from outside for testing.

## Building a tree in C++

JSON is the usual way to describe a tree, but the factory actually builds from
a format-independent description, **`NodeDef`**. You can fill one in yourself:

| `NodeDef` field | JSON equivalent |
|---|---|
| `type` | `"type"` |
| `name` | `"name"` |
| `ports` (a string-to-string map) | `"ports"` |
| `children` | `"children"` |
| `subtree_id`, `remap` | `"id"`, `"remap"` of a `SubTree` |

and pass it to `factory.createTreeFromDefinition(root)`. Port values are
strings here, exactly as JSON values are stored. This is useful for generating
trees in code or for embedding a fixed tree without shipping a file. For a
definition with named trees, fill a `TreeSet` (`root` plus a `trees` map) and
pass that instead. See
[examples/programmatic.cpp](../../examples/programmatic.cpp).

## Watching a tree: TreeObserver

To log, visualize, or record a run, attach an **observer**. Its
`onStatusChange()` is called every time a node's status changes, with the node,
the old and new status, and the tick number. An observer only watches: it gets
a `const` node and must not throw.

## Steering a tree: PreTickHook

A **pre-tick hook** is called before each node's tick. Returning a status
**replaces** the tick (the node's own `tick()` is not called); returning
`std::nullopt` lets the node tick normally. Use it to inject faults in tests,
substitute nodes that need real hardware, or pause a tree in a debugger-like
tool.

Both are off by default and cost only a null-pointer check when unused.

## The program

```cpp
#include <iostream>
#include <optional>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Prints every status change: a minimal live log.
class PrintObserver : public TreeObserver {
 public:
  void onStatusChange(const TreeNode& node, Status previous, Status next,
                      uint64_t tick_index) noexcept override {
    std::cout << "  tick " << tick_index << ": " << node.name() << " "
              << toString(previous) << " -> " << toString(next) << "\n";
  }
};

// Forces any node named "check-sensor" to fail, without touching its code.
class FaultInjector : public PreTickHook {
 public:
  std::optional<Status> onPreTick(const TreeNode& node, uint64_t /*tick_index*/) noexcept override {
    if (node.name() == "check-sensor") {
      return Status::Failure;
    }
    return std::nullopt;  // tick normally
  }
};

int main() {
  ActionTreeFactory factory;
  factory.registerSimpleCondition("Check", [](TreeNode&) { return Status::Success; });
  factory.registerSimpleAction("Act", [](TreeNode&) { return Status::Success; });

  // Fallback { Check "check-sensor", Act "recover" }, assembled in C++.
  NodeDef check;
  check.type = "Check";
  check.name = "check-sensor";

  NodeDef recover;
  recover.type = "Act";
  recover.name = "recover";

  NodeDef root;
  root.type = "Fallback";
  root.name = "root";
  root.children = {check, recover};

  Result<Tree> built = factory.createTreeFromDefinition(root);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Tree& tree = built.value();

  PrintObserver observer;
  tree.setObserver(&observer);

  std::cout << "--- normal run ---\n";
  tree.tickOnce();

  FaultInjector injector;
  tree.setPreTickHook(&injector);
  std::cout << "--- with the sensor check forced to fail ---\n";
  tree.tickOnce();
  return 0;
}
```

Output:

```
--- normal run ---
  tick 1: check-sensor IDLE -> SUCCESS
  tick 1: check-sensor SUCCESS -> IDLE
  tick 1: root IDLE -> SUCCESS
--- with the sensor check forced to fail ---
  tick 2: check-sensor IDLE -> FAILURE
  tick 2: recover IDLE -> SUCCESS
  tick 2: check-sensor FAILURE -> IDLE
  tick 2: recover SUCCESS -> IDLE
```

## Reading the log

- In tick 1, `check-sensor` succeeds, so the `Fallback` is done. Before
  returning, the `Fallback` **resets its children** to `IDLE` - that is the
  `SUCCESS -> IDLE` line - so they are ready for the next run. Then `root`
  records `SUCCESS`. `recover` is never ticked, so it never appears.
- In tick 2, the hook forces `check-sensor` to `FAILURE` without running it, so
  the `Fallback` falls through to `recover`. `root` is `SUCCESS` again; since
  its status did **not change**, no line is printed for it. The observer
  reports changes, not ticks.
- The tick number comes from the tree: it increases by one per `tickOnce()`.

A hook may not force `RUNNING` on a condition (conditions can never be
`RUNNING`); doing so is reported as a `LogicError` from `tickOnce()`.

## Lifetimes

`setObserver` and `setPreTickHook` take raw pointers; the tree does not own
them. Keep the observer and the hook alive for as long as the tree may be
ticked, or detach them with `setObserver(nullptr)` / `setPreTickHook(nullptr)`.

[examples/instrumentation.cpp](../../examples/instrumentation.cpp) attaches an
observer and a fault-injecting hook to a multi-tick tree.

## Where to go from here

You have now seen every part of the core library. From here:

- [features.en.md](../features.en.md) - the compact reference of all features, nodes,
  and APIs.
- [examples/](../../examples/README.md) - one runnable app per concept.
- [spec/core.en.md](../spec/core.en.md) and
  [spec/tree-format.en.md](../spec/tree-format.en.md) - the precise rules, when you
  need the exact behavior of a node or of the JSON format.

## Try it

- Make the hook force `recover` to `FAILURE` as well. What does `root` report,
  and what does the observer print for it?
- Count ticks per node with an observer and print a summary at the end.
- Build the chapter 2 tree with `NodeDef`s instead of JSON.

Previous: [Chapter 9](09-multiple-files.en.md) -
Back to the [tutorial index](README.en.md)

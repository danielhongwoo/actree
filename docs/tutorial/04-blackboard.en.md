# Chapter 4 - Sharing data: the blackboard

*This is the English translation of the Korean original [04-blackboard.md](04-blackboard.md). On any divergence the Korean wins.*

Goal: pass data from one node to another, and between the tree and your C++
code.

## The problem

In chapter 3 every port value was a fixed literal written in the JSON. Often a
value is only known at run time: one node **measures** something and a later
node **uses** it. The nodes should not know about each other, so they need a
shared place to put data.

## The blackboard

The **blackboard** is a key/value store shared by the nodes of a tree. Keys are
strings; values are one of a fixed set of types: `bool`, `int`, `long`,
`unsigned`, `unsigned long`, `float`, `double`, `std::string`.

Nodes do not use blackboard keys directly. They still use ports, and the JSON
decides where a port points:

| Port value in JSON | Meaning |
|---|---|
| `"hello"`, `42`, `true` | a **literal** (as in chapter 3) |
| `"{battery}"` | a **reference** to the blackboard entry `battery` |

A value is a reference only when the **whole string** is wrapped in braces. The
node code is the same in both cases - `getInput<int>("level")` works whether
`level` is the literal `23` or the reference `{battery}`. This is what makes a
node reusable: the tree, not the node, decides where data comes from and where
it goes.

To **write**, a node calls `setOutput("port", value)`. The value is stored in
the blackboard entry the port refers to. `setOutput` returns `false` if the port
is not configured in the JSON.

## The program

`ReadBattery` writes the battery level; `IsBatteryLow` reads it. They are
connected only through the blackboard key `battery`.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Produces a value: writes the battery level to its "level" output port.
class ReadBattery : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    const int level = 23;  // pretend we asked the hardware
    std::cout << "  [ReadBattery] level = " << level << "\n";
    return setOutput("level", level) ? Status::Success : Status::Failure;
  }
};

// Consumes a value: compares the "level" input port to a "min" threshold.
class IsBatteryLow : public ConditionNode {
 public:
  using ConditionNode::ConditionNode;

 protected:
  Status tick() override {
    std::optional<int> level = getInput<int>("level");
    const int min = getInput<int>("min").value_or(30);
    if (!level) {
      return Status::Failure;
    }
    const bool low = *level < min;
    std::cout << "  [IsBatteryLow] " << *level << " < " << min << " ? "
              << (low ? "yes" : "no") << "\n";
    return low ? Status::Success : Status::Failure;
  }
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<ReadBattery>("ReadBattery");
  factory.registerNodeType<IsBatteryLow>("IsBatteryLow");
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("") << "\n";
    return Status::Success;
  });

  // Seed the blackboard from C++ before building the tree.
  Blackboard::Ptr bb = Blackboard::create();
  (void)bb->set("robot", std::string("R2"));

  const char* json = R"({
    "root": {
      "type": "Sequence",
      "children": [
        { "type": "ReadBattery", "ports": { "level": "{battery}" } },
        { "type": "IsBatteryLow", "ports": { "level": "{battery}", "min": 30 } },
        { "type": "SetBlackboard", "ports": { "output_key": "mode", "value": "charging" } },
        { "type": "Say", "ports": { "message": "{robot}" } }
      ]
    }
  })";

  Result<Tree> built = factory.createTreeFromJson(json, bb);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Status result = built.value().tickOnce();
  std::cout << "result: " << toString(result) << "\n";

  // Read back what the tree wrote. get() returns an optional variant.
  if (auto battery = bb->get("battery")) {
    std::cout << "battery = " << std::get<int>(*battery) << "\n";
  }
  if (auto mode = bb->get("mode")) {
    std::cout << "mode = " << std::get<std::string>(*mode) << "\n";
  }
  return 0;
}
```

Output:

```
  [ReadBattery] level = 23
  [IsBatteryLow] 23 < 30 ? yes
  [Say] R2
result: SUCCESS
battery = 23
mode = charging
```

## What to notice

- **Both nodes call their port `level`**, but that name is local to each node.
  The JSON connects both to the same entry, `{battery}`. Pointing
  `IsBatteryLow`'s `level` at another key would disconnect them without changing
  any C++.
- **Ports mix freely**: `IsBatteryLow` reads `level` from the blackboard and
  `min` from a literal.
- **`SetBlackboard`** is a built-in action that writes a value without any C++:
  `output_key` names the entry, `value` is a literal (stored as a string) or a
  `{src}` reference to copy.
- **The C++ side** shares the same blackboard:
  - `Blackboard::create()` makes one; pass it as the second argument of
    `createTreeFromJson` so the tree uses it. (Without it, the tree creates its
    own; `tree.blackboard()` returns it either way.)
  - `bb->set(key, value)` writes; the value must be one of the blackboard types,
    so wrap a string literal in `std::string(...)`. `set` returns `bool` and is
    marked `[[nodiscard]]`; the `(void)` says we deliberately ignore it.
  - `bb->get(key)` returns `std::optional<BlackboardValue>`, empty when the key
    does not exist. `BlackboardValue` is a `std::variant`, so read it with
    `std::get<T>` or `std::get_if<T>`.

## Types and conversion

`setOutput("level", 23)` stores an `int`. Reading it back with
`getInput<int>` returns it unchanged. A value stored as a **string** (for
example by `SetBlackboard`, or a literal) is converted on read, just like a
literal port - so `getInput<int>` on the string `"23"` also yields `23`. Reading
an `int` entry as a different type (say `double`) gives an empty optional:
stored values are converted only from strings.

## Branching on data

Two built-in Control nodes choose a branch based on data:

- `IfThenElse` has 2 or 3 children: a condition, a "then" branch, and an
  optional "else" branch.
- `Switch` compares its `variable` port to `case_1`, `case_2`, ... and ticks the
  matching child; the last child is the default.

```json
{ "type": "Switch",
  "ports": { "variable": "{signal}", "case_1": "red", "case_2": "green" },
  "children": [
    { "type": "Stop" },
    { "type": "Go" },
    { "type": "WaitForSignal" }
  ] }
```

[examples/blackboard.cpp](../../examples/blackboard.cpp) runs both, and
[examples/ports.cpp](../../examples/ports.cpp) shows custom nodes passing data
through `setOutput` / `getInput`.

## Try it

- Change `ReadBattery` to report `57`. What does the tree return now?
- Remove `"level": "{battery}"` from `ReadBattery`'s ports. Why does it fail?
- Seed `bb->set("battery", 10)` in C++ and remove the `ReadBattery` node.

Previous: [Chapter 3](03-custom-nodes.en.md) -
Next: [Chapter 5 - Long-running actions](05-async-actions.en.md) -
[Tutorial index](README.en.md)

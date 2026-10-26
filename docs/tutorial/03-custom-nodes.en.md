# Chapter 3 - Writing your own nodes

*This is the English translation of the Korean original [03-custom-nodes.md](03-custom-nodes.md). On any divergence the Korean wins.*

Goal: write Action nodes and Condition nodes as classes, and configure them
from JSON through **input ports**.

## Lambdas vs. classes

`registerSimpleAction` (chapter 1) is handy for tiny nodes. Once a node has
state, or several methods, or you want to reuse it across projects, write a
class instead. There are two base classes for leaf nodes:

| Base class | Use it for | Allowed return values |
|---|---|---|
| `ActionNode` | doing something | `SUCCESS`, `FAILURE`, `RUNNING` |
| `ConditionNode` | answering a yes/no question, with no side effects | `SUCCESS` (yes), `FAILURE` (no) |

A Condition node must never return `RUNNING`: it answers immediately. (There is
also `registerSimpleCondition(id, fn)`, the lambda form of a Condition node.)

A node class needs exactly two things:

1. The constructor `(std::string name, NodeConfig config)`. The easiest way to
   get it is to inherit the base constructor: `using ActionNode::ActionNode;`.
2. An override of `Status tick()`, the behavior run on each tick.

Register the class with `factory.registerNodeType<MyClass>("MyId")`.

## Ports: configuring a node from JSON

A node reads its parameters through **ports**: named values given in the JSON
`ports` object.

```json
{ "type": "Greet", "ports": { "who": "Alice", "times": 2 } }
```

Inside the node, `getInput<T>("port")` reads a port and converts it to `T`:

```cpp
std::optional<int> times = getInput<int>("times");
```

It returns `std::optional<T>`, which is **empty** when the port is not set in
the JSON or its value cannot be converted to `T` (for example `"three"` as an
`int`). That gives you two common patterns:

- Optional port with a default: `getInput<int>("times").value_or(1)`
- Required port: check the optional and return `FAILURE` if it is empty.

JSON port values may be strings, numbers, or booleans; they are stored as text
and converted when read, so `2` and `"2"` are the same to `getInput<int>`. A
JSON real number is stored in a normalized form (`1.5` becomes `"1.500000"`),
so quote it (`"1.5"`) if you need the exact text.
Built-in conversions exist for `std::string`, `bool`, `int`, `long`,
`unsigned`, `unsigned long`, `float`, and `double`.

## The program

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// A synchronous action: does its work inside one tick.
class Greet : public ActionNode {
 public:
  using ActionNode::ActionNode;  // inherit the (name, NodeConfig) constructor

 protected:
  Status tick() override {
    // Read the "who" port. It is optional, so fall back to a default.
    std::string who = getInput<std::string>("who").value_or("stranger");
    // Read a required numeric port. A missing or non-numeric value is an error.
    std::optional<int> times = getInput<int>("times");
    if (!times) {
      std::cout << "  [" << name() << "] missing or bad 'times' port\n";
      return Status::Failure;
    }
    for (int i = 0; i < *times; ++i) {
      std::cout << "  [" << name() << "] hello, " << who << "\n";
    }
    return Status::Success;
  }
};

// A condition: answers a yes/no question and must never return RUNNING.
class IsDaytime : public ConditionNode {
 public:
  using ConditionNode::ConditionNode;

 protected:
  Status tick() override {
    bool daytime = getInput<bool>("daytime").value_or(true);
    std::cout << "  [" << name() << "] " << (daytime ? "yes" : "no") << "\n";
    return daytime ? Status::Success : Status::Failure;
  }
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<Greet>("Greet");
  factory.registerNodeType<IsDaytime>("IsDaytime");

  const char* json = R"({
    "root": {
      "type": "Sequence",
      "children": [
        { "type": "IsDaytime", "ports": { "daytime": true } },
        { "type": "Greet", "name": "greet-alice", "ports": { "who": "Alice", "times": 2 } },
        { "type": "Greet", "name": "greet-nobody", "ports": { "times": "three" } }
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
  [IsDaytime] yes
  [greet-alice] hello, Alice
  [greet-alice] hello, Alice
  [greet-nobody] missing or bad 'times' port
result: FAILURE
```

The condition passes, `greet-alice` reads both ports and greets twice, and
`greet-nobody` fails because `"three"` is not an `int` - which makes the whole
`Sequence` fail. Notice that a bad port value is **not** a build error: ports
are read while ticking, so the node decides what a missing value means.

## One instance per node

The factory creates a **separate object** for every node in the JSON. Here two
`Greet` objects exist, one per instance, so member variables are per-instance
state. A node object lives as long as its `Tree`, so it can keep state between
ticks (chapter 5 relies on this).

## Custom port types

To read a port as your own type, specialize `convertFromString<T>` in namespace
`actree`. Throw on bad input; `getInput` turns the exception into an empty
optional.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

// A custom type that a port can be read as.
struct Point2D {
  double x = 0;
  double y = 0;
};

// Teach actree to parse "x;y" into a Point2D. The specialization must be in
// namespace actree. Throw on bad input: getInput turns that into nullopt.
namespace actree {
template <>
inline Point2D convertFromString<Point2D>(const std::string& str) {
  const auto sep = str.find(';');
  if (sep == std::string::npos) {
    throw RuntimeError("expected \"x;y\", got [" + str + "]");
  }
  return Point2D{std::stod(str.substr(0, sep)), std::stod(str.substr(sep + 1))};
}
}  // namespace actree

using namespace actree;

class MoveTo : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    std::optional<Point2D> goal = getInput<Point2D>("goal");
    if (!goal) {
      return Status::Failure;
    }
    std::cout << "  moving to (" << goal->x << ", " << goal->y << ")\n";
    return Status::Success;
  }
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<MoveTo>("MoveTo");
  Result<Tree> built = factory.createTreeFromJson(
      R"({ "root": { "type": "MoveTo", "ports": { "goal": "1.5;-2" } } })");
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
  moving to (1.5, -2)
result: SUCCESS
```

A custom type can be read from a literal like this, but it cannot be **stored**
in the blackboard (next chapter), which holds only the built-in value types.
[examples/ports.cpp](../../examples/ports.cpp) shows a custom port type
alongside nodes that pass data to each other.

## Try it

- Set `"daytime": false`. Which nodes run?
- Give `greet-nobody` a valid `"times"` and remove `"who"`. What does it print?
- Register a condition with `registerSimpleCondition` whose lambda returns
  `Status::Running`, and tick it. A condition returning `RUNNING` is a
  programming error (not a bad input), so it is reported as an exception
  (`actree::LogicError`) thrown from `tickOnce()` rather than as a status. When
  you subclass `ConditionNode` yourself, keeping to `SUCCESS`/`FAILURE` is your
  responsibility.

Previous: [Chapter 2](02-control-flow.en.md) -
Next: [Chapter 4 - Sharing data: the blackboard](04-blackboard.en.md) -
[Tutorial index](README.en.md)

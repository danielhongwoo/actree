# Chapter 1 - Your first tree

*This is the English translation of the Korean original [01-first-tree.md](01-first-tree.md). On any divergence the Korean wins.*

Goal: build the library, write a program that loads a one-node tree from JSON,
run it, and see what happens when something goes wrong.

## What a behavior tree is, in one paragraph

A behavior tree describes **what an agent (a robot, a game character, a
service) should do right now** as a tree of nodes. You do not call the tree like
a function. Instead you **tick** it: a tick is a signal sent to the root, which
passes it down to its children, which do a little work and **return a status**
back up. You tick the tree again and again, typically at a fixed rate. Each
node answers every tick with one of:

| Status | Meaning |
|---|---|
| `SUCCESS` | I did my job. |
| `FAILURE` | I could not do my job. |
| `RUNNING` | I am not done yet - tick me again later. |

That is the whole contract. Everything else in this tutorial is about which
nodes exist, how they combine their children's answers, and how they share
data.

## Step 1: build the library

From the repository root:

```sh
cmake -S . -B build && cmake --build build
```

This produces the static library `build/libactree.a` (plus the tests and the
example apps). The public headers are under `include/`.

## Step 2: the program

Save this as `first_tree.cpp`:

```cpp
#include <iostream>

#include "actree/actree.h"

using namespace actree;

int main() {
  // 1. A factory knows how to create every node type by name.
  ActionTreeFactory factory;

  // 2. Register our own action under the ID "SayHello".
  factory.registerSimpleAction("SayHello", [](TreeNode&) {
    std::cout << "Hello, behavior tree!\n";
    return Status::Success;
  });

  // 3. Describe the tree in JSON: a single node of type "SayHello".
  const char* json = R"({ "root": { "type": "SayHello" } })";

  // 4. Build it. Building can fail, so it returns a Result.
  Result<Tree> built = factory.createTreeFromJson(json);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Tree& tree = built.value();

  // 5. Tick it once and look at the result.
  Status result = tree.tickOnce();
  std::cout << "result: " << toString(result) << "\n";
  return 0;
}
```

Compile and run it:

```sh
c++ -std=c++17 -pthread -Iinclude first_tree.cpp build/libactree.a -o first_tree
./first_tree
```

`-pthread` links the thread library actree uses; some Linux toolchains need it,
and it is harmless elsewhere. A CMake project gets it automatically (below).

Output:

```
Hello, behavior tree!
result: SUCCESS
```

## What just happened

1. **`ActionTreeFactory`** is the registry of node types. It already knows the
   built-in nodes (`Sequence`, `Fallback`, `Inverter`, ... - you will meet them
   in the next chapters). Your own behavior has to be registered before a tree
   can use it.
2. **`registerSimpleAction(id, fn)`** registers an action whose behavior is a
   function. The **ID** is the string you use as `"type"` in JSON. The function
   receives the node itself (`TreeNode&`, ignored here) and returns a `Status`.
3. **The JSON** describes the tree's shape. Each node is an object with a
   `type`; `{"root": <node>}` marks the node the tree starts from.
4. **`createTreeFromJson`** parses the JSON and creates a node object for every
   node in it. The result is a `Tree`, which owns all of its nodes.
5. **`tickOnce()`** sends one tick to the root and returns the root's status.

## Step 3: when something goes wrong

actree reports expected failures - malformed JSON, an unknown node type, a node
with the wrong number of children - as a **`Result<T>`** instead of throwing an
exception. A `Result` either holds a value or an error message:

| Call | Meaning |
|---|---|
| `if (built)` / `built.hasValue()` | did it succeed? |
| `built.value()` | the value (only valid on success) |
| `built.error()` | the error message (only meaningful on failure) |

Delete the `registerSimpleAction` call and run the program again:

```
build error: no node type registered with ID [SayHello]
```

The tree was never built, so nothing was ticked. Always check a `Result` before
calling `value()`.

## Using actree from your own CMake project

The library is the CMake target `actree`. One way to consume it is to add the
repository as a subdirectory:

```cmake
add_subdirectory(path/to/actree actree)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE actree)
```

The second argument names the build directory for actree; CMake requires it
when `path/to/actree` is outside your project's source tree. Linking the target
also adds the include directory, the C++17 requirement, and the thread library.
Under `add_subdirectory`, actree builds only the library: its examples and tests
(which download GoogleTest) are off unless you set `ACTREE_BUILD_EXAMPLES` /
`ACTREE_BUILD_TESTS` to `ON`.

## Try it

- Make `SayHello` return `Status::Failure` and check the printed result.
- Break the JSON (remove a closing brace) and read the error message.
- Add `"name": "greeter"` to the node and print `node.name()` inside the lambda
  (change `[](TreeNode&)` to `[](TreeNode& node)`).

Next: [Chapter 2 - Control flow: Sequence and Fallback](02-control-flow.en.md) -
[Tutorial index](README.en.md)

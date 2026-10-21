# Actree

A dependency-free C++17 behavior tree core engine.
It aims for a simple execution model with a single, unified way of handling
asynchronous actions (no coroutine or thread variants).

New to behavior trees? Start with "Core concepts" in [docs/features.md](docs/features.md).

## Build & test

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure   # GoogleTest (FetchContent)
./build/actree_example trees/sample.json
```

- Core library: C++17, static library target `actree` (zero dependencies)
- Tests: GoogleTest (FetchContent, linked only into the test target)

## Quick example

```cpp
#include "actree/actree.h"
using namespace actree;

ActionTreeFactory factory;
factory.registerSimpleAction("Hello", [](TreeNode&) {
  return Status::Success;
});

Result<Tree> built = factory.createTreeFromJson(R"({
  "root": { "type": "Sequence", "children": [ { "type": "Hello" } ] }
})");
if (built) {
  built.value().tickWhileRunning();
}
```

## Documentation

- [docs/features.md](docs/features.md) - full reference of supported features
- [docs/spec/overview.md](docs/spec/overview.md) - per-component specs (core/editor/runner/analyzer + contracts)
- [docs/coding-guidelines.md](docs/coding-guidelines.md) - coding rules
- [docs/prd.md](docs/prd.md) - vision and roadmap (requirements layer)
- [docs/decisions.md](docs/decisions.md) - decision log
- [docs/design-backlog.md](docs/design-backlog.md) - undecided design items

## Coding standards

This project follows the **[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)**.
See [docs/coding-guidelines.md](docs/coding-guidelines.md) for the project-specific
rules (most important: **prefer return-based error handling over exceptions**)
and how they are enforced.

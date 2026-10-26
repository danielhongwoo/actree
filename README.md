# Actree

A lightweight C++17 behavior tree core engine with a near dependency-free core
(only a small vendored JSON parser, yyjson). It aims for a simple execution model
with a single, tick-based way of handling asynchronous actions (no coroutines),
plus an optional thread-backed node for genuinely blocking calls.

New to behavior trees? Follow the step-by-step [tutorial](docs/tutorial/README.md),
or start with "Core concepts" in [docs/features.md](docs/features.md).

## Objectives

Actree is a behavior tree engine for systems where **reliability matters**, even
though it is **not a hard real-time** library. It targets the higher-level
decision and coordination layer (robot and application behavior), not low-level
control loops such as motor control.

For that use, the design aims for:

- **Predictable memory**: dynamic allocation is front-loaded to tree build and
  initialization; the tick/halt path is designed to run without further
  allocation - no fragmentation or allocator latency building up over time.
- **Exception safety**: expected failures are returned as values (`Result<T>`)
  rather than thrown; exceptions are not used for control flow and do not cross
  the tick or callback boundaries; a failure from untrusted node code is
  isolated and reported instead of crashing the run.
- **Simplicity**: a tick-based async model (no coroutines) with an optional
  thread-backed node for blocking calls, and a near dependency-free C++17 core
  (only a small vendored JSON parser). The
  core tick loop stays single-threaded; timing determinism holds unless a
  threaded node is used.

Beyond the baseline (style: Google C++ Style Guide; rules: C++ Core Guidelines,
see below), the **relevant rules of MISRA C++:2023** are applied to high-risk
constructs (dynamic allocation, exceptions, RTTI, recursion, `std::any`,
`std::function`) - a pragmatic, reviewed subset, not a claim of certified MISRA
conformance. See [docs/cpp-coding-guidelines.md](docs/cpp-coding-guidelines.md).

## Build & test

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure   # GoogleTest (FetchContent)
./build/actree_example trees/sample.json
scripts/coverage.sh                           # code-coverage report (llvm-cov)
```

- Core library: C++17, static library target `actree` (only a vendored JSON
  parser, yyjson - see [docs/external-libraries.md](docs/external-libraries.md))
- Tests: GoogleTest (FetchContent, linked only into the test target)
- Options: `ACTREE_BUILD_EXAMPLES` and `ACTREE_BUILD_TESTS` default to `ON` for
  this checkout and `OFF` when actree is pulled in with `add_subdirectory` /
  `FetchContent`, so a consuming project builds only the library
- Coverage: `scripts/coverage.sh` builds with `-DACTREE_COVERAGE=ON`, runs the
  suite, and reports line/region coverage for `include/actree` and `src`
  (Clang/llvm-cov; `--html` for an annotated report). GCC falls back to gcov.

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

## Examples

The `examples/` directory holds a set of standalone apps, each focused on one
concept: control flow, async actions and Parallel, reactive nodes, decorators,
time-based decorators, the blackboard, custom nodes and ports, thread-backed
actions, subtrees, multi-file trees, building a tree in C++, and observing a
running tree, and controlling time with a manual clock.
They build with the project and print each node as it runs, so a run shows the
tick order.

```sh
./build/actree_ex_reactive                 # one concept per app
./build/actree_example trees/sample.json   # or load a tree from a JSON file
```

See [examples/README.md](examples/README.md) for the full list and what each app
demonstrates.

## Documentation

- [docs/features.md](docs/features.md) - full reference of supported features
- [docs/tutorial/README.md](docs/tutorial/README.md) - step-by-step tutorial in ten chapters
- [docs/spec/overview.md](docs/spec/overview.md) - per-component specs (core/editor/runner/analyzer + contracts)
- [docs/cpp-coding-guidelines.md](docs/cpp-coding-guidelines.md) - coding rules
- [docs/requirements/prd.md](docs/requirements/prd.md) - vision and roadmap (requirements layer)
- [docs/decisions.md](docs/decisions.md) - decision log
- [docs/design-backlog.md](docs/design-backlog.md) - undecided design items
- [docs/comparison-btcpp.md](docs/comparison-btcpp.md) - feature comparison vs BehaviorTree.CPP v3/v4 (reference)
- [docs/external-libraries.md](docs/external-libraries.md) - third-party dependency policy and choices

## Coding standards

Code style follows the **[Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html)**
(formatting and naming); design rules follow the **[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)**.
See [docs/cpp-coding-guidelines.md](docs/cpp-coding-guidelines.md) for the project-specific
rules (most important: **prefer return-based error handling over exceptions**)
and how they are enforced.

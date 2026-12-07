# Actree

A lightweight C++17 behavior tree core engine with a near dependency-free core
(only a small vendored JSON parser, yyjson). It aims for a simple execution model
with a single, tick-based way of handling asynchronous actions (no coroutines),
plus an optional thread-backed node for genuinely blocking calls.

New to behavior trees? Follow the step-by-step [tutorial](docs/tutorial/README.en.md),
or start with "Core concepts" in [docs/features.en.md](docs/features.en.md).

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
conformance. See [docs/cpp-coding-guidelines.en.md](docs/cpp-coding-guidelines.en.md).

## Build & test

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure   # GoogleTest (FetchContent)
./build/actree_example trees/sample.json
scripts/coverage.sh                           # code-coverage report (llvm-cov)
```

- Core library: C++17, static library target `actree` (only a vendored JSON
  parser, yyjson - see [docs/external-libraries.en.md](docs/external-libraries.en.md))
- Tests: GoogleTest (FetchContent, linked only into the test target)
- Options: `ACTREE_BUILD_EXAMPLES` and `ACTREE_BUILD_TESTS` default to `ON` for
  this checkout and `OFF` when actree is pulled in with `add_subdirectory` /
  `FetchContent`, so a consuming project builds only the library
- Coverage: `scripts/coverage.sh` builds with `-DACTREE_COVERAGE=ON`, runs the
  suite, and reports line/region coverage for `include/actree` and `src`
  (Clang/llvm-cov; `--html` for an annotated report). GCC falls back to gcov.
- Platforms: Linux (GCC, Clang), macOS (Clang), and Windows (MSVC); CMake 3.16
  or newer

## Using actree in your project

Either add the source tree to your build:

```cmake
add_subdirectory(third_party/actree)   # or FetchContent
target_link_libraries(my_app PRIVATE actree::actree)
```

or install it once and find the package:

```sh
cmake -S actree -B actree/build -DCMAKE_BUILD_TYPE=Release
cmake --build actree/build
cmake --install actree/build --prefix /opt/actree
```

```cmake
find_package(actree 0.1 REQUIRED)   # with CMAKE_PREFIX_PATH=/opt/actree
target_link_libraries(my_app PRIVATE actree::actree)
```

Linking `actree::actree` brings the include path, C++17, and the thread
library. yyjson is compiled into the library, so it is neither installed nor
needed by consumers.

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

The authoritative docs under `docs/` are written in Korean (`<name>.md`); each
has an English translation next to it (`<name>.en.md`), linked below.

- [docs/features.en.md](docs/features.en.md) - full reference of supported features
- [docs/tutorial/README.en.md](docs/tutorial/README.en.md) - step-by-step tutorial in ten chapters
- [docs/spec/overview.en.md](docs/spec/overview.en.md) - per-component specs (core/editor/runner/analyzer + contracts)
- [docs/cpp-coding-guidelines.en.md](docs/cpp-coding-guidelines.en.md) - coding rules
- [docs/requirements/prd.en.md](docs/requirements/prd.en.md) - vision and roadmap (requirements layer)
- [docs/decisions.en.md](docs/decisions.en.md) - decision log
- [docs/design-backlog.en.md](docs/design-backlog.en.md) - undecided design items
- [docs/comparison-btcpp.en.md](docs/comparison-btcpp.en.md) - feature comparison vs BehaviorTree.CPP v3/v4 (reference)
- [docs/external-libraries.en.md](docs/external-libraries.en.md) - third-party dependency policy and choices

## Coding standards

Code style follows the **[Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html)**
(formatting and naming); design rules follow the **[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)**.
See [docs/cpp-coding-guidelines.en.md](docs/cpp-coding-guidelines.en.md) for the project-specific
rules (most important: **prefer return-based error handling over exceptions**)
and how they are enforced.

## License

Actree is released under the [MIT License](LICENSE). The vendored yyjson
library keeps its own MIT license in
[third_party/yyjson/LICENSE](third_party/yyjson/LICENSE).

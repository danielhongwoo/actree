# Actree

A lightweight C++17 behavior tree core engine with a near dependency-free core
(only a small vendored JSON parser, yyjson). It aims for a simple execution model
with a single, tick-based way of handling asynchronous actions (no coroutines),
plus an optional thread-backed node for genuinely blocking calls.

New to behavior trees? Start with "Core concepts" in [docs/features.md](docs/features.md).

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

`actree_example` loads a tree from a JSON file and ticks it to completion,
printing each node as it runs so the tick order is visible. The runner registers
a small palette of demo leaf nodes (`Say`, `Succeed`, `Fail`, `RunFor`,
`CheckFlag`, `TrueForTicks`, plus the robot-themed nodes used by `sample.json`);
the control, decorator, and built-in action nodes come from the library.

```sh
./build/actree_example trees/<name>.json
```

| Tree | Demonstrates |
|---|---|
| `sample.json` | Sequence, SequenceWithMemory, RetryUntilSuccessful, and a stateful async action |
| `fallback.json` | Fallback recovering after its primary child fails |
| `parallel.json` | Parallel with `success_count` 2; the still-running child is halted once the threshold is met |
| `switch.json` | Switch selecting a case by a blackboard `variable` (written with SetBlackboard) |
| `ifthenelse.json` | IfThenElse taking the else branch from a blackboard-driven condition |
| `reactive.json` | ReactiveSequence re-checking its guard every tick and halting the running child when the guard turns false (ends in FAILURE by design) |
| `whiledoelse.json` | WhileDoElse halting the `do` branch when the condition flips, then running `else` |
| `decorators.json` | Repeat, Inverter, ForceSuccess, and Delay (a 50 ms deferral) |
| `subtree.json` | A named SubTree with boundary `remap`, reading a parent value through its own scope |

## Documentation

- [docs/features.md](docs/features.md) - full reference of supported features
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

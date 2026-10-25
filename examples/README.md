# Examples

Each example is a standalone app focused on one concept. They share a small
palette of demo leaf nodes (`demo_nodes.h`); the control, decorator, and
built-in action nodes come from the library. Every node prints as it runs, so a
run shows the tick order.

The examples build with the project:

    cmake -S . -B build && cmake --build build

Then run any of them:

    ./build/actree_ex_sequence_fallback
    ./build/actree_ex_try_catch
    ./build/actree_ex_async_parallel
    ./build/actree_ex_reactive
    ./build/actree_ex_decorators
    ./build/actree_ex_time
    ./build/actree_ex_blackboard
    ./build/actree_ex_subtree
    ./build/actree_ex_multi_file
    ./build/actree_ex_programmatic
    ./build/actree_example trees/sample.json

| App | Concept | Built-in nodes shown |
|---|---|---|
| `actree_ex_sequence_fallback` | ordered control flow | Sequence, Fallback, SequenceWithMemory |
| `actree_ex_try_catch` | error handling / guaranteed cleanup | TryCatch |
| `actree_ex_async_parallel` | async actions, Parallel, and ParallelAll | Parallel, ParallelAll (with a stateful async action) |
| `actree_ex_reactive` | re-evaluate children every tick | ReactiveSequence, ReactiveFallback, WhileDoElse |
| `actree_ex_decorators` | result and repeat decorators | Inverter, ForceSuccess, ForceFailure, Repeat, RetryUntilSuccessful, KeepRunningUntilFailure, RunOnce |
| `actree_ex_time` | time-based decorators | Delay, Timeout |
| `actree_ex_blackboard` | shared data and branching | SetBlackboard, Switch, IfThenElse |
| `actree_ex_subtree` | composition and scope | SubTree (with a boundary remap) |
| `actree_ex_multi_file` | split a tree across JSON files | `include` + createTreeFromFile (SubTree across files) |
| `actree_ex_programmatic` | build a tree in C++ | createTreeFromDefinition (no JSON) |
| `actree_example` (file_runner) | load a tree from a `.json` file | runs `trees/sample.json` |

Some demos end in FAILURE by design (ForceFailure, the ReactiveSequence guard,
KeepRunningUntilFailure, and the firing Timeout): that is the lesson, not an
error. The process exit code reflects only whether the demo ran (nonzero means a
build error in the example itself).

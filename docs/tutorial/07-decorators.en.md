# Chapter 7 - Decorator nodes and error handling

*This is the English translation of the Korean original [07-decorators.md](07-decorators.md). On any divergence the Korean wins.*

Goal: change how a single child behaves - retry it, repeat it, invert it, limit
its time - and guarantee cleanup when something fails.

## Decorator nodes

A **Decorator node** has exactly one child. It ticks the child and then changes
the result, or decides whether and how often to tick it. Decorator nodes let you
add "retry three times" or "give up after 2 seconds" around any subtree
without touching the nodes inside it.

| Decorator node | Ports | What it does |
|---|---|---|
| `Inverter` | - | `SUCCESS` <-> `FAILURE`; `RUNNING` passes through |
| `ForceSuccess` | - | turns a finished child's result into `SUCCESS` |
| `ForceFailure` | - | turns a finished child's result into `FAILURE` |
| `RetryUntilSuccessful` | `num_attempts` (default 1, `-1` = forever) | re-ticks the child after a `FAILURE`, up to `num_attempts` tries |
| `Repeat` | `num_cycles` (default 1, `-1` = forever) | re-ticks the child after a `SUCCESS` until it has succeeded `num_cycles` times; fails on the first `FAILURE` |
| `KeepRunningUntilFailure` | - | returns `RUNNING` while the child succeeds; returns `FAILURE` when it fails |
| `RunOnce` | - | runs the child to completion once, then replays that result without ticking it again (kept even across `halt()`) |
| `Timeout` | `msec` (default 0 = fail at once) | fails (and halts the child) if the child has not finished within `msec` milliseconds |
| `Delay` | `delay_msec` (default 0) | waits `delay_msec` milliseconds (returning `RUNNING`) before ticking the child |

In JSON a Decorator node is written like a Control node with a one-element
`children` array.

## The program

`Flaky` fails a configurable number of times and then succeeds - a stand-in for
a network connection or a grasp that does not always work.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Fails on its first "fail_times" ticks, then succeeds.
class Flaky : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    ++calls_;
    const bool ok = calls_ > getInput<int>("fail_times").value_or(0);
    std::cout << "  [" << name() << "] attempt " << calls_ << " -> "
              << (ok ? "SUCCESS" : "FAILURE") << "\n";
    return ok ? Status::Success : Status::Failure;
  }

 private:
  int calls_ = 0;
};

void run(ActionTreeFactory& factory, const std::string& title, const std::string& json) {
  std::cout << "=== " << title << " ===\n";
  Result<Tree> built = factory.createTreeFromJson(json);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return;
  }
  Status s = built.value().tickWhileRunning();
  std::cout << "result: " << toString(s) << "\n";
}

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<Flaky>("Flaky");
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("") << "\n";
    return Status::Success;
  });

  run(factory, "RetryUntilSuccessful", R"({
    "root": { "type": "RetryUntilSuccessful", "ports": { "num_attempts": 5 },
              "children": [ { "type": "Flaky", "name": "connect", "ports": { "fail_times": 2 } } ] }
  })");

  run(factory, "Inverter", R"({
    "root": { "type": "Inverter",
              "children": [ { "type": "Flaky", "name": "door-locked", "ports": { "fail_times": 1 } } ] }
  })");

  run(factory, "Repeat", R"({
    "root": { "type": "Repeat", "ports": { "num_cycles": 3 },
              "children": [ { "type": "Say", "ports": { "message": "beep" } } ] }
  })");

  run(factory, "TryCatch", R"({
    "root": { "type": "TryCatch", "children": [
      { "type": "Say", "ports": { "message": "grab the cup" } },
      { "type": "Flaky", "name": "lift-cup", "ports": { "fail_times": 1 } },
      { "type": "Say", "ports": { "message": "serve" } },
      { "type": "Say", "ports": { "message": "cleanup: open gripper" } }
    ] }
  })");
  return 0;
}
```

Output:

```
=== RetryUntilSuccessful ===
  [connect] attempt 1 -> FAILURE
  [connect] attempt 2 -> FAILURE
  [connect] attempt 3 -> SUCCESS
result: SUCCESS
=== Inverter ===
  [door-locked] attempt 1 -> FAILURE
result: SUCCESS
=== Repeat ===
  [Say] beep
  [Say] beep
  [Say] beep
result: SUCCESS
=== TryCatch ===
  [Say] grab the cup
  [lift-cup] attempt 1 -> FAILURE
  [Say] cleanup: open gripper
result: FAILURE
```

Note that `RetryUntilSuccessful` and `Repeat` loop **within one tick** as long
as the child finishes immediately; they only return `RUNNING` (and continue on
the next tick) when the child itself returns `RUNNING`.

## Timeouts

`Timeout` measures elapsed time from the first tick of its run, in the tree's
**tick time**: the tree reads its clock once per `tickOnce`, and by default that
clock is the system's steady clock, so this is real time. Wrapped around an
action that never finishes:

```cpp
// Never finishes on its own.
class Spin : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override { return Status::Running; }
  Status onRunning() override { return Status::Running; }
  void onHalted() override { std::cout << "  [" << name() << "] halted\n"; }
};
```

```json
{ "type": "Timeout", "ports": { "msec": 50 },
  "children": [ { "type": "Spin", "name": "wait-for-reply" } ] }
```

Ticking it with `tickWhileRunning(std::chrono::milliseconds(10))` prints, after
about 50 ms:

```
  [wait-for-reply] halted
result: FAILURE
```

The timeout is only checked when the decorator is ticked, so its precision is
limited by how often you tick the tree.

## Controlling time

Waiting 50 ms is fine here, but a test of a 10-minute timeout should not take 10
minutes. Give the tree a **`ManualClock`** and you decide when time passes: it
starts at 0, and `advance()` (or `set()`) moves it instantly. Drive the loop
with `tickOnce` yourself - `tickWhileRunning` sleeps in real time and would never
see a manual clock move.

```cpp
#include <chrono>
#include <iostream>

#include "actree/actree.h"

using namespace actree;

// Never finishes on its own.
class Spin : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override { return Status::Running; }
  Status onRunning() override { return Status::Running; }
  void onHalted() override { std::cout << "  [" << name() << "] halted\n"; }
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<Spin>("Spin");
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Timeout", "ports": { "msec": 50 },
              "children": [ { "type": "Spin", "name": "wait-for-reply" } ] }
  })");
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Tree& tree = built.value();

  ManualClock clock;      // starts at 0; we decide when time passes
  tree.setClock(&clock);  // the tree reads it once per tickOnce

  Status s = Status::Running;
  while (s == Status::Running) {
    s = tree.tickOnce();
    std::cout << "t = " << std::chrono::duration_cast<std::chrono::milliseconds>(
                               tree.tickTime()).count()
              << " ms: " << toString(s) << "\n";
    clock.advance(std::chrono::milliseconds(20));  // 20 ms per tick, instantly
  }
  return 0;
}
```

Output, instantly:

```
t = 0 ms: RUNNING
t = 20 ms: RUNNING
t = 40 ms: RUNNING
  [wait-for-reply] halted
t = 60 ms: FAILURE
```

The same works for `Delay`, and for a simulator: set the clock to the
simulation time before each tick. If that time jumps back (a simulator reset),
the tree counts the step as zero, so running timers keep their progress instead
of freezing. [examples/clock.cpp](../../examples/clock.cpp) shows stepping,
a reset, and replaying recorded tick times.

## Error handling with TryCatch

`TryCatch` is a Control node whose **last child is the "catch"** and whose other
children are the "try" body:

- The try children run in order, like a `Sequence`.
- If all of them succeed, `TryCatch` returns `SUCCESS` and the catch never runs.
- If one fails, the remaining try children are skipped and the **catch runs**.
  `TryCatch` then returns `FAILURE` once the catch has finished - whatever the
  catch itself returned.

The catch is for **cleanup**, not recovery: it guarantees that something
happens on the failure path (release the gripper, close the valve), while still
reporting the failure upwards. To recover instead (try plan B and report
success), use a `Fallback`. Compare the TryCatch run above: `serve` was skipped,
`cleanup` ran, and the result is still `FAILURE`.

Combine them freely: a `Fallback` whose first child is a `TryCatch` gives "try
plan A with guaranteed cleanup, otherwise plan B".

See [examples/decorators.cpp](../../examples/decorators.cpp),
[examples/time.cpp](../../examples/time.cpp), and
[examples/try_catch.cpp](../../examples/try_catch.cpp).

## Try it

- Set `num_attempts` to `2` for `connect`. What is the result?
- Put the `RetryUntilSuccessful` around the `lift-cup` node inside the
  `TryCatch`. Does the cleanup still run?
- Wrap `Spin` in `Delay` (`"delay_msec": 100`) inside the `Timeout`. Is the
  child ever ticked?
- In the `ManualClock` program, advance by 50 ms instead of 20. On which tick
  does the `Timeout` fail?

Previous: [Chapter 6](06-reactive-parallel.en.md) -
Next: [Chapter 8 - Reusing trees: subtrees](08-subtrees.en.md) -
[Tutorial index](README.en.md)

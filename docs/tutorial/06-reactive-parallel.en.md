# Chapter 6 - Reacting to change and doing things at once

*This is the English translation of the Korean original [06-reactive-parallel.md](06-reactive-parallel.md). On any divergence the Korean wins.*

Goal: make a running tree notice when a condition changes, and run several
actions during the same ticks.

## The problem with remembering

In chapter 5, `Sequence` **remembered** its running child and went straight
back to it on the next tick. That is efficient, but it means the conditions
before the running child are **not checked again**. If a robot checks "battery
ok?" once and then patrols for an hour, it will not notice the battery running
out.

**Reactive** Control nodes solve this: they re-evaluate their children **from
the first one on every tick**. If an earlier child's answer changes, they react
at once, halting the child that was running.

## The program

The same tree is run twice, once with `Sequence` and once with
`ReactiveSequence`. Before cycle 3 the application flips the blackboard entry
`battery_ok` to `false`, as if a sensor reported a change between ticks.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Same idea as chapter 5: one step per tick toward "goal".
class MoveTo : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override {
    goal_ = getInput<int>("goal").value_or(0);
    pos_ = 0;
    return Status::Running;
  }
  Status onRunning() override {
    ++pos_;
    std::cout << "  [" << name() << "] at " << pos_ << "\n";
    return pos_ >= goal_ ? Status::Success : Status::Running;
  }
  void onHalted() override { std::cout << "  [" << name() << "] halted at " << pos_ << "\n"; }

 private:
  int goal_ = 0;
  int pos_ = 0;
};

// Runs a tree, flipping the "battery_ok" blackboard entry to false before the
// given cycle - as if a sensor reported a change between ticks.
void run(ActionTreeFactory& factory, const std::string& title, const std::string& json) {
  std::cout << "=== " << title << " ===\n";
  Blackboard::Ptr bb = Blackboard::create();
  (void)bb->set("battery_ok", true);
  Result<Tree> built = factory.createTreeFromJson(json, bb);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return;
  }
  Tree& tree = built.value();
  for (int cycle = 1; cycle <= 10; ++cycle) {
    if (cycle == 3) {
      std::cout << "  (battery drops)\n";
      (void)bb->set("battery_ok", false);
    }
    Status s = tree.tickOnce();
    std::cout << "cycle " << cycle << ": " << toString(s) << "\n";
    if (s != Status::Running) {
      break;
    }
  }
}

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<MoveTo>("MoveTo");
  factory.registerSimpleCondition("IsBatteryOk", [](TreeNode& self) {
    const bool ok = self.getInput<bool>("ok").value_or(false);
    std::cout << "  [IsBatteryOk] " << (ok ? "yes" : "no") << "\n";
    return ok ? Status::Success : Status::Failure;
  });

  run(factory, "Sequence (checks the battery once)", R"({
    "root": { "type": "Sequence", "children": [
      { "type": "IsBatteryOk", "ports": { "ok": "{battery_ok}" } },
      { "type": "MoveTo", "name": "patrol", "ports": { "goal": 4 } }
    ] }
  })");

  run(factory, "ReactiveSequence (checks the battery every tick)", R"({
    "root": { "type": "ReactiveSequence", "children": [
      { "type": "IsBatteryOk", "ports": { "ok": "{battery_ok}" } },
      { "type": "MoveTo", "name": "patrol", "ports": { "goal": 4 } }
    ] }
  })");
  return 0;
}
```

Output:

```
=== Sequence (checks the battery once) ===
  [IsBatteryOk] yes
cycle 1: RUNNING
  [patrol] at 1
cycle 2: RUNNING
  (battery drops)
  [patrol] at 2
cycle 3: RUNNING
  [patrol] at 3
cycle 4: RUNNING
  [patrol] at 4
cycle 5: SUCCESS
=== ReactiveSequence (checks the battery every tick) ===
  [IsBatteryOk] yes
cycle 1: RUNNING
  [IsBatteryOk] yes
  [patrol] at 1
cycle 2: RUNNING
  (battery drops)
  [IsBatteryOk] no
  [patrol] halted at 1
cycle 3: FAILURE
```

With `Sequence`, `IsBatteryOk` runs once and the patrol carries on regardless.
With `ReactiveSequence`, the condition runs on every tick; when it fails, the
running `patrol` is **halted** (its `onHalted()` prints) and the node fails.

## The reactive family

| Node | Re-checks every tick | Typical use |
|---|---|---|
| `ReactiveSequence` | all children from the first | "keep doing X **while** these conditions hold" |
| `ReactiveFallback` | all children from the first | "do the highest-priority option that applies right now"; a higher-priority child that starts succeeding halts a running lower-priority one |
| `WhileDoElse` | its condition (child 0) | run the "do" branch while the condition holds, else the "else" branch; flipping the condition halts the branch that was running. When the branch finishes, `WhileDoElse` returns its result (it does not loop by itself) |

Rule of thumb: put **conditions** first in a reactive node and **at most one
long-running action** after them. Reactive nodes re-tick the earlier children
on every tick, so an earlier action that returns `RUNNING` would halt the ones
after it. See [examples/reactive.cpp](../../examples/reactive.cpp).

## Doing several things at once: Parallel

`Parallel` ticks **all** of its children on every tick (one after another, in
the same thread - "parallel" means their runs overlap in time, not that they
run on multiple cores). It finishes based on two thresholds, set as ports:

| Port | Default | Meaning |
|---|---|---|
| `success_count` | `-1` (all children) | succeed once this many children have succeeded |
| `failure_count` | `1` | fail once this many children have failed |

A negative value counts from the number of children (`-1` = all). It also fails
as soon as so many children have failed that `success_count` can no longer be
reached. A child that has finished is not ticked again in the same run. When the
node decides, the children still running are **halted**.

A race - succeed as soon as either arm reaches its goal:

```json
{ "type": "Parallel", "ports": { "success_count": 1 }, "children": [
  { "type": "MoveTo", "name": "left-arm",  "ports": { "goal": 2 } },
  { "type": "MoveTo", "name": "right-arm", "ports": { "goal": 4 } }
] }
```

Ticked with `tickWhileRunning()`:

```
  [left-arm] at 1
  [right-arm] at 1
  [left-arm] at 2
  [right-arm] halted at 1
result: SUCCESS
```

## ParallelAll: wait for everyone

`ParallelAll` never stops a child early. It ticks every unfinished child until
**all** of them are done, then returns `FAILURE` if at least `failure_count`
(default `1`) children failed, otherwise `SUCCESS`. Use it when every branch
must finish no matter what - for example, several independent cleanup steps.
[examples/async_parallel.cpp](../../examples/async_parallel.cpp) compares the
two.

## Try it

- In the reactive run, remove the `break` from the loop and flip `battery_ok`
  back to `true` before cycle 5. Does the patrol resume where it was, or start
  over? (Hint: what does `onStart()` do?)
- Change the race to `"success_count": -1`. When does it finish?
- Make one `Parallel` child fail immediately. What happens to the other one?

Previous: [Chapter 5](05-async-actions.en.md) -
Next: [Chapter 7 - Decorator nodes and error handling](07-decorators.en.md) -
[Tutorial index](README.en.md)

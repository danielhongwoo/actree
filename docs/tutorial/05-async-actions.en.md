# Chapter 5 - Long-running actions

*This is the English translation of the Korean original [05-async-actions.md](05-async-actions.md). On any divergence the Korean wins.*

Goal: write actions that take many ticks to finish, drive the tree from your
application's main loop, and stop a running action cleanly.

## Why not just block?

Moving a robot across a room takes seconds. If an action's `tick()` blocked
until the robot arrived, the whole tree would freeze: no other node could react
to a battery alarm or an obstacle. Behavior trees solve this with the
`RUNNING` status:

> Do a small piece of work, return `RUNNING`, and continue on the next tick.

Every tick stays short, so the tree remains responsive. No threads and no
coroutines are needed.

## StatefulActionNode

`StatefulActionNode` structures an action that spans several ticks. Instead of
`tick()`, you implement three callbacks:

| Callback | Called when | Return |
|---|---|---|
| `onStart()` | the first tick of a run (node was idle) | `RUNNING` to continue, or `SUCCESS`/`FAILURE` to finish at once |
| `onRunning()` | every following tick while it is `RUNNING` | `RUNNING`, `SUCCESS`, or `FAILURE` |
| `onHalted()` | it is interrupted while `RUNNING` (optional) | nothing - clean up here |

Progress between ticks lives in member variables. Initialize them in
`onStart()` so the node can run again later.

## The program

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Moves one step per tick toward a goal. It never blocks: each tick does a
// little work and returns RUNNING until the goal is reached.
class MoveTo : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;

  Status onStart() override {
    goal_ = getInput<int>("goal").value_or(0);
    pos_ = 0;
    std::cout << "  [" << name() << "] start, goal " << goal_ << "\n";
    return Status::Running;
  }

  Status onRunning() override {
    ++pos_;
    std::cout << "  [" << name() << "] at " << pos_ << "\n";
    return pos_ >= goal_ ? Status::Success : Status::Running;
  }

  void onHalted() override {
    std::cout << "  [" << name() << "] halted at " << pos_ << "\n";
  }

 private:
  int goal_ = 0;
  int pos_ = 0;
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<MoveTo>("MoveTo");

  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Sequence", "children": [
      { "type": "MoveTo", "name": "to-kitchen", "ports": { "goal": 3 } },
      { "type": "MoveTo", "name": "to-door",    "ports": { "goal": 2 } }
    ] }
  })");
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Tree& tree = built.value();

  // The application's main loop: one tick per cycle.
  for (int cycle = 1; cycle <= 10; ++cycle) {
    Status s = tree.tickOnce();
    std::cout << "cycle " << cycle << ": " << toString(s) << "\n";
    if (s != Status::Running) {
      break;
    }
    // ... the rest of the application's frame: sensors, rendering, sleep ...
  }

  // Interrupting: start again, then halt mid-way.
  std::cout << "--- run again, halt after 2 cycles ---\n";
  tree.tickOnce();
  tree.tickOnce();
  tree.halt();
  std::cout << "root status after halt: " << toString(tree.root()->status()) << "\n";
  return 0;
}
```

Output:

```
  [to-kitchen] start, goal 3
cycle 1: RUNNING
  [to-kitchen] at 1
cycle 2: RUNNING
  [to-kitchen] at 2
cycle 3: RUNNING
  [to-kitchen] at 3
  [to-door] start, goal 2
cycle 4: RUNNING
  [to-door] at 1
cycle 5: RUNNING
  [to-door] at 2
cycle 6: SUCCESS
--- run again, halt after 2 cycles ---
  [to-kitchen] start, goal 3
  [to-kitchen] at 1
  [to-kitchen] halted at 1
root status after halt: IDLE
```

## How RUNNING travels up

- In cycle 1, `to-kitchen` returns `RUNNING`. The `Sequence` returns `RUNNING`
  too, **remembering** which child is running.
- In cycles 2-3, the `Sequence` goes straight back to `to-kitchen` (it does not
  restart from the first child) and calls its `onRunning()`.
- In cycle 3, `to-kitchen` succeeds, so in the **same tick** the `Sequence`
  moves on and starts `to-door`.
- In cycle 6, `to-door` succeeds and so does the `Sequence`. The `Sequence` is
  then ready to start over from its first child; the second run shows that.

So a node's status is one of `IDLE` (not started, or reset), `RUNNING`,
`SUCCESS`, or `FAILURE`. `IDLE` is never returned from a tick; it only describes
a node that has not been ticked in the current run.

## The tick loop is yours

actree does not own a thread or a timer. **You** decide when to tick:

- `tree.tickOnce()` ticks once and returns immediately. Call it from your own
  loop (a control loop, a game frame, a timer callback). This is the usual
  choice in an application.
- `tree.tickWhileRunning(sleep)` is a convenience for tools and tests: it ticks
  until the root is no longer `RUNNING`, sleeping `sleep` (default 1 ms) between
  ticks. It blocks the calling thread until the tree finishes.

## Stopping: halt()

`tree.halt()` interrupts the tree: every `RUNNING` node is told to stop (its
`onHalted()` runs) and every node is reset to `IDLE` (the one exception,
`RunOnce`, appears in chapter 7). The next tick starts the tree from the
beginning. Control nodes also halt children on their own - for example when a
reactive node changes its mind (next chapter) or a timeout fires (chapter 7). Put cleanup that must happen when an action is cut short - stop
the motors, cancel a request - in `onHalted()`.

## Genuinely blocking calls: ThreadedActionNode

Some work cannot be cut into small steps, such as a blocking library call.
`ThreadedActionNode` runs that work on a worker thread while the tree keeps
ticking (the node returns `RUNNING` until the worker finishes):

| Callback | Runs on | Purpose |
|---|---|---|
| `onStart()` | the tick thread | read input ports |
| `work()` | the worker thread | the blocking work; return `SUCCESS`/`FAILURE`. **Must not** touch the blackboard or call `tickTime()` (read what it needs in `onStart()`). Check `isHaltRequested()` and return early when it is set. |
| `onComplete(result)` | the tick thread | write output ports |

```cpp
// Wraps a blocking call (here: a sleep standing in for a slow library call).
class SlowQuery : public ThreadedActionNode {
 public:
  using ThreadedActionNode::ThreadedActionNode;

 protected:
  // Tick thread: read inputs here, never in work().
  void onStart() override { query_ = getInput<std::string>("query").value_or("?"); }

  // Worker thread: the blocking work. No blackboard access here.
  Status work() override {
    for (int i = 0; i < 5; ++i) {
      if (isHaltRequested()) {
        return Status::Failure;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    answer_ = "answer to " + query_;
    return Status::Success;
  }

  // Tick thread: write outputs here.
  void onComplete(Status result) override {
    if (result == Status::Success) {
      (void)setOutput("answer", answer_);
    }
  }

 private:
  std::string query_;
  std::string answer_;
};
```

With `{ "type": "SlowQuery", "ports": { "query": "weather", "answer": "{reply}" } }`,
ticking until done leaves `"answer to weather"` in the blackboard entry `reply`.

A thread cannot be killed, so `halt()` sets the halt flag and then **waits** for
`work()` to return - a `work()` that never checks `isHaltRequested()` makes
`halt()` block. Always halt a tree that may still be running before destroying
it. Prefer `StatefulActionNode` whenever the work can be split into ticks.

[examples/async_parallel.cpp](../../examples/async_parallel.cpp) uses a
similar multi-tick action, and
[examples/threaded.cpp](../../examples/threaded.cpp) runs a
`ThreadedActionNode`, including a `Timeout` that halts it.

## Try it

- Make `to-kitchen`'s `onStart()` return `Status::Success` when `goal` is `0`,
  and set its goal to `0`. How many cycles does the run take now?
- Replace the loop with `tree.tickWhileRunning()`.

Previous: [Chapter 4](04-blackboard.en.md) -
Next: [Chapter 6 - Reacting to change and doing things at once](06-reactive-parallel.en.md) -
[Tutorial index](README.en.md)

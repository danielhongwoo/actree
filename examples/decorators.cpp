// Example: decorators (single-child nodes that transform or repeat a child).
//
//  - Inverter: swaps Success <-> Failure (Running passes through).
//  - ForceSuccess: always Success once the child finishes.
//  - ForceFailure: always Failure once the child finishes.
//  - Repeat: re-runs the child until it succeeds num_cycles times.
//  - RetryUntilSuccessful: re-runs the child on failure up to num_attempts.
//  - KeepRunningUntilFailure: re-runs the child while it succeeds; ends on
//    failure.
//  - RunOnce: runs the child once, then replays the latched result.
//
// (Delay and Timeout, the time-based decorators, are in examples/time.cpp.)

#include <iostream>

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  int rc = 0;

  // Inverter turns the child's Failure into Success.
  rc |= actree_demo::runJson(factory, "Inverter flips Failure to Success", R"({
    "root": { "type": "Inverter",
      "children": [ { "type": "Fail", "name": "inner" } ] }
  })");

  // ForceSuccess reports Success even though the child failed.
  rc |= actree_demo::runJson(factory, "ForceSuccess masks a failing child", R"({
    "root": { "type": "ForceSuccess",
      "children": [ { "type": "Fail", "name": "inner" } ] }
  })");

  // ForceFailure reports Failure even though the child succeeded (so this demo
  // ends in Failure by design).
  rc |= actree_demo::runJson(factory, "ForceFailure masks a succeeding child",
                             R"({
    "root": { "type": "ForceFailure",
      "children": [ { "type": "Succeed", "name": "inner" } ] }
  })");

  // Repeat re-runs the child until it has succeeded num_cycles times.
  rc |= actree_demo::runJson(factory, "Repeat runs the child 3 times", R"({
    "root": { "type": "Repeat", "ports": { "num_cycles": "3" },
      "children": [ { "type": "Say", "name": "beep", "ports": { "message": "beep" } } ] }
  })");

  // RetryUntilSuccessful re-runs the child on failure. The flaky check fails
  // twice then passes, so the third attempt succeeds (within num_attempts=5).
  rc |= actree_demo::runJson(factory,
                             "RetryUntilSuccessful retries until success",
                             R"({
    "root": { "type": "RetryUntilSuccessful", "ports": { "num_attempts": "5" },
      "children": [ { "type": "FalseForTicks", "name": "flaky-check", "ports": { "ticks": "2" } } ] }
  })");

  // KeepRunningUntilFailure re-runs the child while it succeeds and ends when
  // it fails. The guard succeeds 3 times then fails, so the node ends in
  // Failure by design.
  rc |= actree_demo::runJson(factory,
                             "KeepRunningUntilFailure loops until failure",
                             R"({
    "root": { "type": "KeepRunningUntilFailure",
      "children": [ { "type": "TrueForTicks", "name": "guard", "ports": { "ticks": "3" } } ] }
  })");

  // RunOnce runs its child to completion once, then replays that result for the
  // rest of its life without re-running the child - even across a halt(). We
  // tick by hand to show it: "init" runs only on tick 1; tick 2 and a tick
  // after halt() replay Success without running "init" again.
  factory.registerSimpleAction("init-once", [calls = 0](TreeNode& n) mutable {
    ++calls;
    std::cout << "  [init-once] " << n.name() << " ran (call " << calls
              << ")\n";
    return Status::Success;
  });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "RunOnce",
      "children": [ { "type": "init-once", "name": "init" } ] }
  })");
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 2;
  }
  Tree& tree = built.value();
  std::cout << "=== RunOnce runs the child once, then replays (even across "
               "halt) ===\n";
  std::cout << "tick 1 (child runs):\n";
  Status t1 = tree.tickOnce();
  std::cout << "  -> " << toString(t1) << "\n";
  std::cout << "tick 2 (replayed, child not run):\n";
  Status t2 = tree.tickOnce();
  std::cout << "  -> " << toString(t2) << "\n";
  tree.halt();  // completed RunOnce: halt is a no-op, the latch survives
  std::cout << "tick 3 after halt() (still replayed, child still not run):\n";
  Status t3 = tree.tickOnce();
  std::cout << "  -> " << toString(t3) << "\n\n";

  return rc;
}

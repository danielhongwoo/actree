// Example: basic control flow - Sequence, Fallback, SequenceWithMemory.
//
//  - Sequence           ticks children in order, fails fast, succeeds when all
//                       succeed.
//  - Fallback           tries children in order, succeeds on the first success,
//                       fails when all fail.
//  - SequenceWithMemory like Sequence, but after a child FAILS it resumes from
//                       that child on the next tick instead of restarting - the
//                       children that already succeeded are not re-ticked.

#include <iostream>

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  int rc = 0;

  // (1) Sequence runs step-1, then a Fallback that recovers from a failing
  // primary, then step-3. The Fallback turns the inner failure into a success,
  // so the whole Sequence succeeds.
  rc |=
      actree_demo::runJson(factory, "Sequence with a recovering Fallback", R"({
    "root": {
      "type": "Sequence",
      "children": [
        { "type": "Say", "name": "step-1", "ports": { "message": "first" } },
        { "type": "Fallback", "children": [
          { "type": "Fail", "name": "primary" },
          { "type": "Say", "name": "recover", "ports": { "message": "recovered" } }
        ] },
        { "type": "Say", "name": "step-3", "ports": { "message": "third" } }
      ]
    }
  })");

  // (2) SequenceWithMemory resume-after-failure. "flaky-check" (a
  // FalseForTicks) fails on its first evaluation and passes on its second, so
  // we tick the tree by hand to watch the resume: tick 1 runs setup (success)
  // then flaky-check (fail) and the sequence fails there; tick 2 resumes AT
  // flaky-check (setup is NOT re-ticked), it passes, then final runs. A plain
  // Sequence would restart and re-run setup on tick 2.
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": {
      "type": "SequenceWithMemory",
      "children": [
        { "type": "Say", "name": "setup", "ports": { "message": "prepare once" } },
        { "type": "FalseForTicks", "name": "flaky-check", "ports": { "ticks": "1" } },
        { "type": "Say", "name": "final", "ports": { "message": "done" } }
      ]
    }
  })");
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 2;
  }
  Tree& tree = built.value();
  std::cout << "=== SequenceWithMemory resumes from the failed child ===\n";
  std::cout << "tick 1 (setup runs, flaky-check fails):\n";
  Status first = tree.tickOnce();
  std::cout << "  -> " << toString(first) << "\n";
  std::cout << "tick 2 (resumes at flaky-check; setup is NOT re-run):\n";
  Status second = tree.tickOnce();
  std::cout << "  -> " << toString(second) << "\n\n";

  return rc;
}

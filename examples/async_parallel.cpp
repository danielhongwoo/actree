// Example: asynchronous actions and the Parallel / ParallelAll control nodes.
//
// An async action returns Running to mean "not finished yet" and is ticked
// again next tick (see RunFor in demo_nodes.h - no threads, no coroutines).
// Parallel ticks all children each tick and completes on a threshold:
//   - success_count children succeed -> Success (default -1 = all children)
//   - failure_count children fail    -> Failure (default 1 = any one failure)
//   When a threshold is met, the children still Running are halted.
// ParallelAll is the predictable sibling: it never halts a child early. It
// ticks every child to completion first, then returns Failure if at least
// failure_count children failed, otherwise Success.

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  int rc = 0;

  // Parallel with success_count=2: three jobs of different lengths run
  // together. Once the two shorter jobs (A after 2 ticks, B after 4) have
  // succeeded the threshold is met, so the longest job (C) is halted mid-run
  // instead of finishing - watch for "job-C halted at ...".
  rc |= actree_demo::runJson(factory, "Parallel completes on success_count=2",
                             R"({
    "root": {
      "type": "Parallel",
      "ports": { "success_count": "2" },
      "children": [
        { "type": "RunFor", "name": "job-A", "ports": { "ticks": "2" } },
        { "type": "RunFor", "name": "job-B", "ports": { "ticks": "4" } },
        { "type": "RunFor", "name": "job-C", "ports": { "ticks": "6" } }
      ]
    }
  })");

  // ParallelAll with the SAME three jobs: it never halts a child early, so every
  // job runs to completion (each prints "done", none is "halted") and the node
  // returns Success only once the longest job has finished.
  rc |= actree_demo::runJson(factory,
                             "ParallelAll runs every child to completion",
                             R"({
    "root": {
      "type": "ParallelAll",
      "children": [
        { "type": "RunFor", "name": "job-A", "ports": { "ticks": "2" } },
        { "type": "RunFor", "name": "job-B", "ports": { "ticks": "4" } },
        { "type": "RunFor", "name": "job-C", "ports": { "ticks": "6" } }
      ]
    }
  })");

  // ParallelAll never short-circuits on failure: job-X fails on the first tick,
  // but the node keeps ticking the other jobs to completion (both reach "done")
  // before returning Failure, because the default failure_count=1 is met.
  rc |= actree_demo::runJson(factory,
                             "ParallelAll waits for all, even after a failure",
                             R"({
    "root": {
      "type": "ParallelAll",
      "children": [
        { "type": "Fail", "name": "job-X" },
        { "type": "RunFor", "name": "job-A", "ports": { "ticks": "3" } },
        { "type": "RunFor", "name": "job-B", "ports": { "ticks": "5" } }
      ]
    }
  })");

  return rc;
}

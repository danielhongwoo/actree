// Example: asynchronous actions and the Parallel control node.
//
// An async action returns Running to mean "not finished yet" and is ticked
// again next tick (see RunFor in demo_nodes.h - no threads, no coroutines).
// Parallel ticks all children within one tick and completes on a threshold:
//   - success_count children succeed -> Success (default -1 = all children)
//   - failure_count children fail    -> Failure (default 1 = any one failure)
// When the success threshold is met, the children still Running are halted.

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  // Three jobs of different lengths run together; success_count is 2. Once the
  // two shorter jobs (A after 2 ticks, B after 4) have succeeded, the threshold
  // is met and the longest job (C) is halted mid-run instead of finishing.
  return actree_demo::runJson(factory, "Parallel completes on success_count=2",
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
}

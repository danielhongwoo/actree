// Example: the TryCatch control node (guaranteed cleanup / error handling).
//
// Children 0..N-2 are the "try" body, run in order like a Sequence; the last
// child is the "catch". If every try step succeeds, TryCatch succeeds and the
// catch is skipped. If a try step fails, the remaining try steps are skipped,
// the catch runs (cleanup/rollback), and TryCatch returns Failure regardless of
// the catch's own result. A way to guarantee cleanup without scripting.

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  int rc = 0;

  // Happy path: every try step succeeds, so the catch (rollback) never runs.
  rc |= actree_demo::runJson(factory,
                             "TryCatch: try body succeeds, catch skipped",
                             R"({
    "root": { "type": "TryCatch", "children": [
      { "type": "Say", "name": "open",    "ports": { "message": "open file" } },
      { "type": "Say", "name": "write",   "ports": { "message": "write data" } },
      { "type": "Say", "name": "rollback","ports": { "message": "roll back" } }
    ] }
  })");

  // A try step fails: the later try steps are skipped, the catch runs the
  // cleanup, and the node ends in Failure (watch that "write-more" never runs).
  rc |= actree_demo::runJson(factory, "TryCatch: a try step fails, catch runs",
                             R"({
    "root": { "type": "TryCatch", "children": [
      { "type": "Say",  "name": "open",     "ports": { "message": "open file" } },
      { "type": "Fail", "name": "write" },
      { "type": "Say",  "name": "write-more","ports": { "message": "write more" } },
      { "type": "Say",  "name": "rollback",  "ports": { "message": "roll back" } }
    ] }
  })");

  return rc;
}

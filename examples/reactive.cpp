// Example: reactive control - ReactiveSequence, ReactiveFallback, WhileDoElse.
//
// Reactive nodes re-evaluate their children from the start on every tick (not
// just the one left Running), so a guard that changes is re-checked each tick
// and a branch left Running is halted the moment the decision changes. The demo
// guards (TrueForTicks / FalseForTicks, see demo_nodes.h) flip after N ticks so
// the re-evaluation is visible.

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  int rc = 0;

  // ReactiveSequence re-ticks the guard every tick while the work runs. The
  // guard holds for 3 ticks, then turns false and the running work is halted,
  // so the whole node ends in Failure (the intended outcome here).
  rc |= actree_demo::runJson(factory, "ReactiveSequence guard halts the work",
                             R"({
    "root": {
      "type": "ReactiveSequence",
      "children": [
        { "type": "TrueForTicks", "name": "guard", "ports": { "ticks": "3" } },
        { "type": "RunFor", "name": "work", "ports": { "ticks": "10" } }
      ]
    }
  })");

  // ReactiveFallback re-ticks the higher-priority option every tick. While the
  // "primary" fails, the "fallback" work runs; when the primary recovers (turns
  // true after 3 ticks), the running fallback is halted and the node succeeds.
  rc |= actree_demo::runJson(factory,
                             "ReactiveFallback halts the fallback on recovery",
                             R"({
    "root": {
      "type": "ReactiveFallback",
      "children": [
        { "type": "FalseForTicks", "name": "primary", "ports": { "ticks": "3" } },
        { "type": "RunFor", "name": "fallback", "ports": { "ticks": "10" } }
      ]
    }
  })");

  // WhileDoElse is the reactive IfThenElse: the condition is re-checked every
  // tick. While it holds, the "do" branch runs; when it flips after 2 ticks the
  // running "do" is halted and the "else" branch runs instead.
  rc |= actree_demo::runJson(factory, "WhileDoElse switches branch on the flip",
                             R"({
    "root": {
      "type": "WhileDoElse",
      "children": [
        { "type": "TrueForTicks", "name": "condition", "ports": { "ticks": "2" } },
        { "type": "RunFor", "name": "do-work", "ports": { "ticks": "10" } },
        { "type": "Say", "name": "else-branch", "ports": { "message": "switched to else" } }
      ]
    }
  })");

  return rc;
}

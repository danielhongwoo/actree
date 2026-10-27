// Example: time-based decorators - Delay and Timeout.
//
//  - Delay   defers its child by delay_msec of real time, returning Running and
//            not ticking the child until the delay elapses.
//  - Timeout fails (and halts the child) if the child does not finish within
//            msec of real time.
//
// Both use std::chrono::steady_clock, so the run takes real wall-clock time.

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  int rc = 0;

  // Delay waits 50 ms (returning Running, child untouched), then ticks the
  // child.
  rc |= actree_demo::runJson(factory, "Delay defers the child by 50 ms", R"({
    "root": { "type": "Delay", "ports": { "delay_msec": "50" },
      "children": [ { "type": "Say", "name": "delayed", "ports": { "message": "ran after the delay" } } ] }
  })");

  // Timeout fires: the child needs far more ticks than the 15 ms budget allows,
  // so Timeout halts it and returns Failure (the intended outcome here).
  rc |=
      actree_demo::runJson(factory, "Timeout halts a child that runs too long",
                           R"({
    "root": { "type": "Timeout", "ports": { "msec": "15" },
      "children": [ { "type": "RunFor", "name": "slow-job", "ports": { "ticks": "1000" } } ] }
  })");

  // Timeout does not fire: the child finishes well within a 60 s budget, so
  // Timeout passes the child's Success through.
  rc |= actree_demo::runJson(factory,
                             "Timeout passes a child that finishes in time",
                             R"({
    "root": { "type": "Timeout", "ports": { "msec": "60000" },
      "children": [ { "type": "RunFor", "name": "quick-job", "ports": { "ticks": "3" } } ] }
  })");

  return rc;
}

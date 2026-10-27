// Example: control time with a ManualClock (no sleeping).
//
// Time-based nodes (Timeout, Delay) read the tree's tick time: one clock
// reading per tickOnce, of which the tree adds only the non-negative difference
// to its own timeline (starting at 0). Supplying a ManualClock lets a test, a
// lockstep simulator, or a replay decide what time it is, so these runs are
// exact and instant. The host drives tickOnce itself: tickWhileRunning sleeps
// in real time and would never see a manual clock move.
//
//   1. Step time by hand: the Delay ends and the job finishes at exact times.
//   2. Coarser steps: the job overruns its Timeout, which fails it.
//   3. A simulator reset steps the clock back: timers keep their progress and
//      resume at once instead of freezing until the clock catches up.
//   4. Replay the tick times recorded in part 3 into a fresh tree: the
//      recorded tick times (not the raw readings) reproduce the run.

#include <chrono>
#include <iostream>
#include <string>
#include <vector>

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;
using std::chrono::milliseconds;

namespace {

long long ms(std::chrono::nanoseconds t) {
  return std::chrono::duration_cast<milliseconds>(t).count();
}

// Delay 300 ms, then run a two-tick job that must finish within 200 ms.
const char* const kTree = R"({
  "root": {
    "type": "Sequence",
    "children": [
      { "type": "Delay", "name": "warm-up", "ports": { "delay_msec": 300 },
        "children": [
          { "type": "Say", "name": "start", "ports": { "message": "warm-up done" } }
        ] },
      { "type": "Timeout", "name": "deadline", "ports": { "msec": 200 },
        "children": [
          { "type": "RunFor", "name": "job", "ports": { "ticks": 2 } }
        ] }
    ]
  }
})";

// Ticks until the root stops running, setting the clock from `readings`
// (milliseconds) before each tick. Returns the tick time after each tick.
std::vector<long long> run(Tree& tree, ManualClock& clock,
                           const std::vector<long long>& readings) {
  std::vector<long long> tick_times;
  Status status = Status::Running;
  for (size_t i = 0; i < readings.size() && status == Status::Running; ++i) {
    clock.set(milliseconds(readings[i]));
    status = tree.tickOnce();
    tick_times.push_back(ms(tree.tickTime()));
    std::cout << "  clock " << readings[i] << " ms -> tick time "
              << tick_times.back() << " ms: " << toString(status) << "\n";
  }
  return tick_times;
}

// Builds the demo tree on a fresh ManualClock and runs it on `readings`.
int demo(ActionTreeFactory& factory, const std::string& title,
         const std::vector<long long>& readings,
         std::vector<long long>* tick_times = nullptr) {
  Result<Tree> built = factory.createTreeFromJson(kTree);
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 2;
  }
  ManualClock clock;
  built.value().setClock(&clock);
  std::cout << "=== " << title << " ===\n";
  std::vector<long long> seen = run(built.value(), clock, readings);
  if (tick_times != nullptr) {
    *tick_times = seen;
  }
  std::cout << "\n";
  return 0;
}

}  // namespace

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);
  int rc = 0;

  // 1. One tick every 100 ms of manual time. The Delay ends at exactly 300 ms;
  //    the job then starts and finishes 100 ms into its 200 ms limit.
  rc |= demo(factory, "1. stepping a ManualClock by hand",
             {0, 100, 200, 300, 400, 500});

  // 2. One tick every 300 ms: the job starts at 300 ms, and on its next tick
  //    300 ms have elapsed - at least the 200 ms limit - so the Timeout halts
  //    it and fails.
  rc |= demo(factory, "2. coarse steps: the job overruns its Timeout",
             {0, 300, 600});

  // 3. The simulator resets its clock from 5200 ms to 0 during the warm-up.
  //    The backward step adds nothing; the Delay keeps the 200 ms it had and
  //    completes once the clock has moved 100 ms further.
  std::vector<long long> recorded;
  rc |= demo(factory, "3. a simulator reset steps the clock back",
             {5000, 5200, 0, 50, 100, 200, 300}, &recorded);

  // 4. Replay: feed the tick times recorded in part 3 - not its raw clock
  //    readings - into a fresh tree. They start at 0 and never decrease, so
  //    the replayed tree sees the same times and makes the same decisions,
  //    with no reset to reproduce.
  std::vector<long long> replayed;
  rc |= demo(factory, "4. replaying the tick times recorded in part 3",
             recorded, &replayed);
  std::cout << "same tick times as the recording: "
            << (replayed == recorded ? "yes" : "no") << "\n";
  return rc;
}

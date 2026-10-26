#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "test_helpers.h"

//--------------------------------------------------------------------
// Time: the tree clock, tick time, and Timeout / Delay measured in tick time
// (core spec "Time"). Every test drives time with a manual or scripted clock;
// none sleeps.

using std::chrono::milliseconds;
using std::chrono::nanoseconds;

namespace {
// Builds nodes directly into a Tree (as the factory does), so they share the
// tree's tick time.
template <typename T, typename... Args>
T* own(Tree& tree, Args&&... args) {
  auto node = std::make_unique<T>(std::forward<Args>(args)...);
  T* raw = node.get();
  tree.own(std::move(node));
  return raw;
}

// Records the tick time it observes on every tick.
class TimeProbe : public ActionNode {
 public:
  using ActionNode::ActionNode;
  std::vector<nanoseconds> seen;

 protected:
  Status tick() override {
    seen.push_back(tickTime());
    return Status::Success;
  }
};

// Returns the scripted readings in order (repeating the last) and counts reads.
class ScriptedClock : public Clock {
 public:
  explicit ScriptedClock(std::vector<nanoseconds> readings)
      : readings_(std::move(readings)) {}
  int reads = 0;
  nanoseconds now() noexcept override {
    const auto i = static_cast<size_t>(reads);
    ++reads;
    return readings_[i < readings_.size() ? i : readings_.size() - 1];
  }

 private:
  std::vector<nanoseconds> readings_;
};

// Advances by 1 ms on every read, so per-use reading would give each node a
// different time.
class AdvancingClock : public Clock {
 public:
  int reads = 0;
  nanoseconds now() noexcept override {
    ++reads;
    return milliseconds(reads);
  }
};

// Pre-tick hook that forces `forced` on `target` only (nullopt elsewhere).
struct ForceStatusOn : PreTickHook {
  const TreeNode* target = nullptr;
  std::optional<Status> forced;
  std::optional<Status> onPreTick(const TreeNode& node,
                                  uint64_t) noexcept override {
    return &node == target ? forced : std::nullopt;
  }
};

// An action that calls setClock on its tree from within a tick.
class SetsClock : public ActionNode {
 public:
  SetsClock(const std::string& n, const NodeConfig& c, Tree& tree)
      : ActionNode(n, c), tree_(tree) {}

 protected:
  Status tick() override {
    tree_.setClock(nullptr);
    return Status::Success;
  }

 private:
  Tree& tree_;
};

// Timeout { Scripted child } in a tree on a manual clock.
struct TimeoutRig {
  Tree tree;
  ManualClock clock;
  TimeoutNode* timeout = nullptr;
  Scripted* child = nullptr;

  explicit TimeoutRig(PortsRemapping ports,
                      std::vector<Status> script = {Status::Running}) {
    timeout = own<TimeoutNode>(tree, "timeout", cfgPorts(std::move(ports)));
    child = own<Scripted>(tree, "child", cfg());
    child->script = std::move(script);
    timeout->setChild(child);
    tree.setRoot(timeout);
    tree.setClock(&clock);
  }
};

// Delay { Scripted child } in a tree on a manual clock.
struct DelayRig {
  Tree tree;
  ManualClock clock;
  DelayNode* delay = nullptr;
  Scripted* child = nullptr;

  explicit DelayRig(PortsRemapping ports,
                    std::vector<Status> script = {Status::Success}) {
    delay = own<DelayNode>(tree, "delay", cfgPorts(std::move(ports)));
    child = own<Scripted>(tree, "child", cfg());
    child->script = std::move(script);
    delay->setChild(child);
    tree.setRoot(delay);
    tree.setClock(&clock);
  }
};
}  // namespace

//--------------------------------------------------------------------
// Clocks and tick time.

TEST(Time, ManualClockStartsAtZeroAndIsSetOrAdvanced) {
  ManualClock clock;
  EXPECT_EQ(clock.now(), nanoseconds(0));
  clock.set(milliseconds(5));
  EXPECT_EQ(clock.now(), milliseconds(5));
  clock.advance(milliseconds(3));
  EXPECT_EQ(clock.now(), milliseconds(8));
}

// Three rules in one scenario: tickTime() is 0 before the first tickOnce; the
// first reading after setClock only sets the baseline (a non-zero origin adds
// nothing); between ticks tree and node tickTime() return the last tick time.
TEST(Time, TickTimeStartsAtZeroAndAccumulatesDeltas) {
  Tree tree;
  auto* probe = own<TimeProbe>(tree, "probe", cfg());
  tree.setRoot(probe);
  ManualClock clock;
  clock.set(
      milliseconds(1000));  // non-zero origin must not leak into tick time
  tree.setClock(&clock);
  EXPECT_EQ(tree.tickTime(), nanoseconds(0));  // before the first tick

  tree.tickOnce();
  clock.advance(milliseconds(30));
  tree.tickOnce();
  clock.advance(milliseconds(12));
  tree.tickOnce();

  EXPECT_EQ(probe->seen,
            (std::vector<nanoseconds>{milliseconds(0), milliseconds(30),
                                      milliseconds(42)}));
  EXPECT_EQ(tree.tickTime(), milliseconds(42));  // last tick time between ticks
  EXPECT_EQ(probe->tickTime(), milliseconds(42));
}

TEST(Time, ClockIsReadExactlyOncePerTickOnce) {
  Tree tree;
  auto* probe = own<TimeProbe>(tree, "probe", cfg());
  tree.setRoot(probe);
  ScriptedClock clock({nanoseconds(0)});
  tree.setClock(&clock);

  tree.tickOnce();
  tree.tickOnce();
  EXPECT_EQ(clock.reads, 2);

  // No other operation reads the clock.
  (void)tree.tickTime();
  (void)probe->tickTime();
  tree.halt();
  probe->executeTick();  // ticked outside tickOnce: no read, last tick time
  EXPECT_EQ(probe->seen.back(), probe->seen.front());
  tree.setClock(&clock);
  EXPECT_EQ(clock.reads, 2);
}

TEST(Time, EveryNodeInATickSeesTheSameTickTime) {
  Tree tree;
  auto* seq = own<SequenceNode>(tree, "seq", cfg());
  auto* a = own<TimeProbe>(tree, "a", cfg());
  auto* b = own<TimeProbe>(tree, "b", cfg());
  seq->addChild(a);
  seq->addChild(b);
  tree.setRoot(seq);
  AdvancingClock clock;
  tree.setClock(&clock);

  tree.tickOnce();
  tree.tickOnce();
  EXPECT_EQ(a->seen, b->seen);
  EXPECT_EQ(a->seen.back(), milliseconds(1));  // readings 1 ms, 2 ms
}

TEST(Time, BackwardStepCountsAsZero) {
  Tree tree;
  auto* probe = own<TimeProbe>(tree, "probe", cfg());
  tree.setRoot(probe);
  ScriptedClock clock(
      {milliseconds(0), milliseconds(80), milliseconds(10), milliseconds(30)});
  tree.setClock(&clock);
  for (int i = 0; i < 4; ++i) {
    tree.tickOnce();
  }
  // The step back to 10 adds nothing; time resumes at once (no catch-up wait).
  EXPECT_EQ(probe->seen,
            (std::vector<nanoseconds>{milliseconds(0), milliseconds(80),
                                      milliseconds(80), milliseconds(100)}));
}

TEST(Time, SwappingClocksNeitherJumpsNorRewinds) {
  Tree tree;
  auto* probe = own<TimeProbe>(tree, "probe", cfg());
  tree.setRoot(probe);
  ManualClock a;
  a.set(milliseconds(500));
  tree.setClock(&a);
  tree.tickOnce();
  a.advance(milliseconds(20));
  tree.tickOnce();  // 20 ms

  ManualClock b;  // a different origin (0)
  tree.setClock(&b);
  tree.tickOnce();  // first reading of b: the gap is not counted
  b.advance(milliseconds(5));
  tree.tickOnce();

  EXPECT_EQ(probe->seen,
            (std::vector<nanoseconds>{milliseconds(0), milliseconds(20),
                                      milliseconds(20), milliseconds(25)}));
}

// Spec: the gap before the first tick after setClock is dropped "even to the
// same clock"; an implementation keyed on the pointer changing misses this.
TEST(Time, SetClockToTheSameClockDropsTheGap) {
  Tree tree;
  auto* probe = own<TimeProbe>(tree, "probe", cfg());
  tree.setRoot(probe);
  ManualClock clock;
  tree.setClock(&clock);
  tree.tickOnce();
  clock.advance(milliseconds(30));
  tree.setClock(&clock);  // same clock: the next reading is a fresh baseline
  tree.tickOnce();
  clock.advance(milliseconds(5));
  tree.tickOnce();
  EXPECT_EQ(probe->seen,
            (std::vector<nanoseconds>{milliseconds(0), milliseconds(0),
                                      milliseconds(5)}));
}

TEST(Time, SetClockNullptrRestoresTheDefault) {
  Tree tree;
  auto* probe = own<TimeProbe>(tree, "probe", cfg());
  tree.setRoot(probe);
  ScriptedClock clock({nanoseconds(0)});
  tree.setClock(&clock);
  tree.tickOnce();
  tree.setClock(nullptr);
  tree.tickOnce();
  tree.tickOnce();
  EXPECT_EQ(clock.reads, 1);  // later ticks read the default clock
  // (The default clock is non-decreasing by construction; `reads == 1` is
  // the assertion that matters here.)
}

TEST(Time, TickTimeSaturatesInsteadOfOverflowing) {
  Tree tree;
  auto* probe = own<TimeProbe>(tree, "probe", cfg());
  tree.setRoot(probe);
  constexpr auto kMin = std::numeric_limits<std::int64_t>::min();
  constexpr auto kMax = std::numeric_limits<std::int64_t>::max();
  ScriptedClock clock({nanoseconds(kMin), nanoseconds(kMax), nanoseconds(kMin),
                       nanoseconds(kMax)});
  tree.setClock(&clock);
  for (int i = 0; i < 4; ++i) {
    tree.tickOnce();
  }
  EXPECT_EQ(probe->seen[1], nanoseconds(kMax));  // the full span saturates
  EXPECT_EQ(probe->seen[3], nanoseconds(kMax));  // and stays saturated
}

TEST(Time, SetClockFromWithinATickIsLogicError) {
  Tree tree;
  auto* node = own<SetsClock>(tree, "sets", cfg(), tree);
  tree.setRoot(node);
  EXPECT_THROW(tree.tickOnce(), LogicError);
  // Leaving the tick (even by an exception) re-allows setClock.
  ManualClock clock;
  EXPECT_NO_THROW(tree.setClock(&clock));
}

TEST(Time, SetClockAllowedBetweenTicksWhileRunning) {
  TimeoutRig rig(PortsRemapping{{"msec", "100"}});
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
  ManualClock other;
  EXPECT_NO_THROW(rig.tree.setClock(&other));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
}

// Chosen behavior (the spec leaves a rootless tickOnce undefined): it throws
// before reading the clock, so a recorder sees no stray reading.
TEST(Time, TickOnceWithoutRootReadsNoClock) {
  Tree tree;
  ScriptedClock clock({nanoseconds(0)});
  tree.setClock(&clock);
  EXPECT_THROW(tree.tickOnce(), LogicError);
  EXPECT_EQ(clock.reads, 0);
}

// Not vacuous: a treeless node that reported 0 or a cached value would fall
// outside [before, after] (steady_clock is far from 0).
TEST(Time, StandaloneNodeReadsTheDefaultClock) {
  Bag b;
  auto* probe = b.add<TimeProbe>("probe", cfg());
  const nanoseconds before = defaultClock().now();
  const nanoseconds seen = probe->tickTime();
  const nanoseconds after = defaultClock().now();
  EXPECT_LE(before, seen);
  EXPECT_LE(seen, after);
}

// API guarantee (not a "Time" spec rule): moving a Tree carries its clock and
// tick time (the instrumentation is heap-held), and the moved-from tree has no
// root, so ticking it is the usual "no root" LogicError.
TEST(Time, MovedTreeKeepsTickTimeAndSourceHasNoRoot) {
  ManualClock clock;
  Tree source;
  source.setRoot(own<TimeProbe>(source, "probe", cfg()));
  source.setClock(&clock);
  source.tickOnce();
  clock.advance(milliseconds(10));
  source.tickOnce();

  Tree moved(std::move(source));
  EXPECT_EQ(moved.tickTime(), milliseconds(10));
  EXPECT_EQ(source.root(), nullptr);  // NOLINT(bugprone-use-after-move)
  EXPECT_THROW(source.tickOnce(),
               LogicError);  // NOLINT(bugprone-use-after-move)

  Tree assigned;
  assigned = std::move(moved);
  clock.advance(milliseconds(5));
  assigned.tickOnce();
  EXPECT_EQ(assigned.tickTime(), milliseconds(15));
  EXPECT_EQ(moved.root(), nullptr);  // NOLINT(bugprone-use-after-move)
}

//--------------------------------------------------------------------
// Timeout.

TEST(Timeout, FailsExactlyWhenElapsedReachesTheLimit) {
  TimeoutRig rig(PortsRemapping{{"msec", "50"}});
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // entry, t = 0
  rig.clock.advance(milliseconds(50) - nanoseconds(1));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // just below the limit
  EXPECT_EQ(rig.child->ticks, 2);
  rig.clock.advance(nanoseconds(1));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Failure);  // elapsed == limit
  EXPECT_EQ(rig.child->ticks, 2);                   // not ticked on that tick
  EXPECT_EQ(rig.child->halts, 1);                   // the Running child halted
  EXPECT_EQ(rig.child->status(), Status::Idle);
}

TEST(Timeout, ZeroOrInvalidLimitFailsOnEntryWithoutTickingChild) {
  for (const char* msec : {"0", "-5", "abc", "99999999999"}) {
    TimeoutRig rig(PortsRemapping{{"msec", msec}});
    EXPECT_EQ(rig.tree.tickOnce(), Status::Failure) << msec;
    EXPECT_EQ(rig.child->ticks, 0) << msec;
  }
  TimeoutRig absent(PortsRemapping{});
  EXPECT_EQ(absent.tree.tickOnce(), Status::Failure);
  EXPECT_EQ(absent.child->ticks, 0);
}

TEST(Timeout, RelaysChildResultAndStartsANewLimitEachRun) {
  TimeoutRig rig(PortsRemapping{{"msec", "50"}},
                 {Status::Running, Status::Success});
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
  rig.clock.advance(milliseconds(40));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Success);  // finished in time

  // A new run measures from its own entry, not the previous run's start.
  rig.child->idx =
      0;  // re-arm the script: Timeout does not halt a terminal child
  rig.clock.advance(milliseconds(40));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // entry at 80 ms
  rig.clock.advance(milliseconds(40));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Success);  // 40 ms into this run
}

TEST(Timeout, LimitIsReadOnceAtEntry) {
  Tree tree;
  auto bb = Blackboard::create();
  ASSERT_TRUE(bb->set("limit", 50));
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"msec", "{limit}"}};
  auto* timeout = own<TimeoutNode>(tree, "timeout", c);
  auto* child = own<Scripted>(tree, "child", cfg());
  child->script = {Status::Running};
  timeout->setChild(child);
  tree.setRoot(timeout);
  ManualClock clock;
  tree.setClock(&clock);

  EXPECT_EQ(tree.tickOnce(), Status::Running);
  ASSERT_TRUE(
      bb->set("limit", 1000));  // changing the port mid-run has no effect
  clock.advance(milliseconds(50));
  EXPECT_EQ(tree.tickOnce(), Status::Failure);
}

TEST(Timeout, HaltEndsTheRun) {
  TimeoutRig rig(PortsRemapping{{"msec", "50"}});
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
  rig.clock.advance(milliseconds(40));
  rig.tree.halt();
  EXPECT_EQ(rig.timeout->status(), Status::Idle);
  EXPECT_EQ(rig.child->halts, 1);  // halt() halts the Running child
  rig.clock.advance(milliseconds(40));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // new run at 80 ms
  rig.clock.advance(milliseconds(40));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // 40 ms into it
}

// A forced result on the Timeout node bypasses tick(), so it does not start a
// run: the limit counts from the first real tick. (The "nor ends" half is
// covered on Delay, which shares the run logic.)
TEST(Timeout, ForcedResultDoesNotStartARun) {
  TimeoutRig rig(PortsRemapping{{"msec", "50"}});
  ForceStatusOn hook;
  hook.target = rig.timeout;
  hook.forced = Status::Running;
  rig.tree.setPreTickHook(&hook);
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // forced at t = 0: no run
  EXPECT_EQ(rig.child->ticks, 0);

  hook.forced = std::nullopt;
  rig.clock.advance(milliseconds(40));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // real entry at 40 ms
  rig.clock.advance(milliseconds(40));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // 40 ms into the run
  rig.clock.advance(milliseconds(10));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Failure);  // 50 ms into the run
}

// When the limit is reached, only a Running child is halted: a child still
// holding the previous run's terminal result is left alone.
TEST(Timeout, LimitPathHaltsOnlyARunningChild) {
  Tree tree;
  auto bb = Blackboard::create();
  ASSERT_TRUE(bb->set("limit", 50));
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"msec", "{limit}"}};
  auto* timeout = own<TimeoutNode>(tree, "timeout", c);
  auto* child = own<Scripted>(tree, "child", cfg());
  child->script = {Status::Success};
  timeout->setChild(child);
  tree.setRoot(timeout);
  ManualClock clock;
  tree.setClock(&clock);

  EXPECT_EQ(tree.tickOnce(), Status::Success);  // run 1: child finished
  ASSERT_EQ(child->status(), Status::Success);
  ASSERT_TRUE(bb->set("limit", 0));
  EXPECT_EQ(tree.tickOnce(), Status::Failure);  // run 2: limit reached at entry
  EXPECT_EQ(child->halts, 0);                   // terminal child not halted
  EXPECT_EQ(child->ticks, 1);
}

//--------------------------------------------------------------------
// Delay.

TEST(Delay, TicksChildExactlyWhenElapsedReachesTheDelay) {
  DelayRig rig(PortsRemapping{{"delay_msec", "100"}});
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // entry, t = 0
  rig.clock.advance(milliseconds(100) - nanoseconds(1));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
  EXPECT_EQ(rig.child->ticks, 0);
  rig.clock.advance(nanoseconds(1));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Success);  // elapsed == delay
  EXPECT_EQ(rig.child->ticks, 1);
}

TEST(Delay, DelayIsNotReappliedWithinARunButIsOnReentry) {
  DelayRig rig(PortsRemapping{{"delay_msec", "100"}},
               {Status::Running, Status::Running, Status::Success});
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
  rig.clock.advance(milliseconds(100));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // child ticked, Running
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // ticked again, no re-wait
  EXPECT_EQ(rig.tree.tickOnce(), Status::Success);
  EXPECT_EQ(rig.child->ticks, 3);

  // A new run waits the full delay again.
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
  EXPECT_EQ(rig.child->ticks, 3);
}

TEST(Delay, HaltWhileWaitingRestartsTheWait) {
  DelayRig rig(PortsRemapping{{"delay_msec", "100"}});
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
  rig.clock.advance(milliseconds(90));
  rig.tree.halt();
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // new run at 90 ms
  rig.clock.advance(milliseconds(90));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // 90 ms into it
  EXPECT_EQ(rig.child->ticks, 0);
}

// halt() after the wait has ended (child Running) must also restart the wait.
TEST(Delay, HaltAfterTheWaitRestartsTheWait) {
  DelayRig rig(PortsRemapping{{"delay_msec", "100"}}, {Status::Running});
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
  rig.clock.advance(milliseconds(100));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // waited; child Running
  EXPECT_EQ(rig.child->ticks, 1);
  rig.tree.halt();
  EXPECT_EQ(rig.child->halts, 1);  // halt() halts the Running child
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // new run waits again
  EXPECT_EQ(rig.child->ticks, 1);
}

// A forced result on the Delay node neither starts nor ends a run: a forced
// terminal result mid-wait leaves the run (and its start) in place.
TEST(Delay, ForcedResultNeitherStartsNorEndsARun) {
  DelayRig rig(PortsRemapping{{"delay_msec", "100"}});
  ForceStatusOn hook;
  hook.target = rig.delay;
  rig.tree.setPreTickHook(&hook);

  hook.forced = Status::Running;
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // t = 0, forced: no run
  rig.clock.advance(milliseconds(40));
  hook.forced = std::nullopt;
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // real entry at 40 ms
  rig.clock.advance(milliseconds(50));
  hook.forced = Status::Success;
  EXPECT_EQ(rig.tree.tickOnce(), Status::Success);  // forced terminal at 90 ms
  rig.clock.advance(milliseconds(40));
  hook.forced = std::nullopt;
  // The discriminating step: an implementation that ended the run on the
  // forced Success would start a new run here and still be waiting at 140 ms.
  // This is still the run started at 40 ms (90 ms elapsed), so it waits ...
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);
  EXPECT_EQ(rig.child->ticks, 0);
  rig.clock.advance(milliseconds(10));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Success);  // ... and ends at 100 ms
  EXPECT_EQ(rig.child->ticks, 1);
}

// End-to-end "simulator reset" scenario (the tick-time rule itself is tested
// in Time.BackwardStepCountsAsZero): the wait keeps what it had accumulated
// and resumes as soon as the clock moves forward again.
TEST(Delay, BackwardStepDoesNotFreezeTheWait) {
  DelayRig rig(PortsRemapping{{"delay_msec", "100"}});
  rig.clock.set(milliseconds(1000));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // entry
  rig.clock.set(milliseconds(1050));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // 50 ms elapsed
  rig.clock.set(milliseconds(0));                   // reset
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // still 50 ms
  rig.clock.set(milliseconds(40));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Running);  // 90 ms
  rig.clock.set(milliseconds(50));
  EXPECT_EQ(rig.tree.tickOnce(), Status::Success);  // 100 ms
}

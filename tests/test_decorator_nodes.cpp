#include <gtest/gtest.h>

#include "test_helpers.h"

TEST(Decorator, InverterFlipsSuccessToFailure) {
  Bag b;
  auto* inv = b.add<InverterNode>("inv", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  inv->setChild(a);
  EXPECT_EQ(inv->executeTick(), Status::Failure);
}

TEST(Decorator, ForceSuccessOnChildFailure) {
  Bag b;
  auto* fs = b.add<ForceSuccessNode>("fs", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  fs->setChild(a);
  EXPECT_EQ(fs->executeTick(), Status::Success);
}

TEST(Decorator, RepeatTicksChildNumCyclesTimes) {
  Bag b;
  auto* rep = b.add<RepeatNode>("rep", cfgPorts({{"num_cycles", "3"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  rep->setChild(a);
  EXPECT_EQ(rep->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 3);
}

TEST(Decorator, RetrySucceedsWithinAttempts) {
  Bag b;
  auto* retry = b.add<RetryNode>("retry", cfgPorts({{"num_attempts", "3"}}));
  auto* a = b.add<FailsThenSucceeds>("a", cfg());
  a->threshold = 2;  // fail twice, then succeed
  retry->setChild(a);
  EXPECT_EQ(retry->executeTick(), Status::Success);
  EXPECT_EQ(a->calls, 3);
}

TEST(Decorator, RetryExhausts) {
  Bag b;
  auto* retry = b.add<RetryNode>("retry", cfgPorts({{"num_attempts", "2"}}));
  auto* c = b.add<FailsThenSucceeds>("c", cfg());
  c->threshold = 5;  // never succeeds within attempts
  retry->setChild(c);
  EXPECT_EQ(retry->executeTick(), Status::Failure);
  EXPECT_EQ(c->calls, 2);  // exhausted after exactly num_attempts tries
}

// These standalone nodes (not in a Tree) read the default steady clock. A large
// delay is always still waiting within a test's run time, so the assertions are
// deterministic without sleeping. The manual-clock tests of Delay and Timeout
// (elapsed-time behavior) are in test_time.cpp.
constexpr int kLongDelayMsec = 60000;

// delay_msec 0 ends the wait on the entry tick: the child is ticked from the
// first tick and its status is returned.
TEST(Decorator, DelayZeroTicksChildImmediately) {
  Bag b;
  auto* delay = b.add<DelayNode>("delay", cfgPorts({{"delay_msec", "0"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  delay->setChild(a);
  EXPECT_EQ(delay->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
}

// An absent port reads as the default (0), so the child ticks immediately.
TEST(Decorator, DelayDefaultsWhenPortAbsent) {
  Bag b;
  auto* delay = b.add<DelayNode>("delay", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  delay->setChild(a);
  EXPECT_EQ(delay->executeTick(), Status::Failure);
  EXPECT_EQ(a->ticks, 1);
}

// A non-integer value also reads as the default (0), as for TimeoutNode.
TEST(Decorator, DelayNonIntegerPortIsDefault) {
  Bag b;
  auto* delay = b.add<DelayNode>("delay", cfgPorts({{"delay_msec", "abc"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  delay->setChild(a);
  EXPECT_EQ(delay->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
}

// "0 or less" ends the wait on entry: a negative delay also ticks immediately.
TEST(Decorator, DelayNegativePortIsNoWait) {
  Bag b;
  auto* delay = b.add<DelayNode>("delay", cfgPorts({{"delay_msec", "-5"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  delay->setChild(a);
  EXPECT_EQ(delay->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
}

// While waiting, every tick returns Running and the child is never ticked.
TEST(Decorator, DelayWaitsBeforeTickingChild) {
  Bag b;
  auto* delay = b.add<DelayNode>(
      "delay", cfgPorts({{"delay_msec", std::to_string(kLongDelayMsec)}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  delay->setChild(a);
  EXPECT_EQ(delay->executeTick(), Status::Running);  // entry tick
  EXPECT_EQ(delay->status(), Status::Running);  // recorded status is Running
  EXPECT_EQ(delay->executeTick(), Status::Running);  // still waiting
  EXPECT_EQ(delay->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 0);
}

// halt() while waiting resets the node to Idle; a later tick is a fresh entry
// that waits again (no elapsed time carried across the halt).
TEST(Decorator, DelayHaltWhileWaitingResetsAndReenters) {
  Bag b;
  auto* delay = b.add<DelayNode>(
      "delay", cfgPorts({{"delay_msec", std::to_string(kLongDelayMsec)}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  delay->setChild(a);
  EXPECT_EQ(delay->executeTick(), Status::Running);
  delay->halt();
  EXPECT_EQ(delay->status(), Status::Idle);
  EXPECT_EQ(a->ticks, 0);
  EXPECT_EQ(a->halts,
            0);  // waiting -> child never ticked, so halt() does not halt it
  EXPECT_EQ(delay->executeTick(), Status::Running);  // re-entry waits again
  EXPECT_EQ(a->ticks, 0);
}

// Once the wait is over and the child is Running, halt() halts the child.
TEST(Decorator, DelayHaltHaltsRunningChild) {
  Bag b;
  auto* delay = b.add<DelayNode>("delay", cfgPorts({{"delay_msec", "0"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running};
  delay->setChild(a);
  EXPECT_EQ(delay->executeTick(), Status::Running);  // delay 0 -> ticks child
  EXPECT_EQ(a->ticks, 1);
  delay->halt();
  EXPECT_EQ(a->halts, 1);
  EXPECT_EQ(delay->status(), Status::Idle);
}

// RunOnce ticks its child once to a terminal status, then replays that status
// on every later tick without ticking the child again.
TEST(Decorator, RunOnceRunsChildOnceThenReplaysSuccess) {
  Bag b;
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  once->setChild(a);
  EXPECT_EQ(once->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
  EXPECT_EQ(once->status(), Status::Success);
  EXPECT_EQ(once->executeTick(), Status::Success);  // replay, not re-run
  EXPECT_EQ(once->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);  // child ticked exactly once
}

// A latched Failure replays as Failure.
TEST(Decorator, RunOnceLatchesFailure) {
  Bag b;
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  once->setChild(a);
  EXPECT_EQ(once->executeTick(), Status::Failure);
  EXPECT_EQ(once->executeTick(), Status::Failure);  // replay
  EXPECT_EQ(a->ticks, 1);
}

// Running is not "completed": the child keeps being ticked until it returns a
// terminal status, which is then latched and replayed.
TEST(Decorator, RunOnceRunsRunningChildToCompletion) {
  Bag b;
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running, Status::Running, Status::Success};
  once->setChild(a);
  EXPECT_EQ(once->executeTick(), Status::Running);
  EXPECT_EQ(once->executeTick(), Status::Running);
  EXPECT_EQ(once->executeTick(), Status::Success);  // latches here
  EXPECT_EQ(a->ticks, 3);
  EXPECT_EQ(once->executeTick(), Status::Success);  // replay
  EXPECT_EQ(a->ticks, 3);                           // child not ticked again
}

// halt() on a completed RunOnce is a no-op: the latched terminal status is kept
// (not reset to Idle), the child is not halted, and a later tick still replays
// without re-running the child.
TEST(Decorator, RunOnceCompletedHaltIsNoOp) {
  Bag b;
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  once->setChild(a);
  EXPECT_EQ(once->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
  once->halt();
  EXPECT_EQ(once->status(), Status::Success);  // still latched, not Idle
  EXPECT_EQ(a->halts, 0);                      // completed child not halted
  EXPECT_EQ(once->executeTick(), Status::Success);  // still replays
  EXPECT_EQ(a->ticks, 1);                           // child never re-run
}

// halt() while the first run is still in progress resets the node to Idle and
// halts the running child; a later entry starts the run over.
TEST(Decorator, RunOnceInProgressHaltResetsAndReenters) {
  Bag b;
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running, Status::Success};
  once->setChild(a);
  EXPECT_EQ(once->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 1);
  once->halt();
  EXPECT_EQ(once->status(), Status::Idle);          // in-progress halt resets
  EXPECT_EQ(a->halts, 1);                           // running child halted
  EXPECT_EQ(once->executeTick(), Status::Running);  // re-entry runs child again
  EXPECT_EQ(a->ticks, 2);
}

// A terminal result forced on the RunOnce node through the pre-tick hook
// latches the same as a real completion: the hook bypasses tick() (so the child
// is never reached), and a later tick replays the latched status without
// ticking the child. This guards the "forced result counts the same" clause
// against a future refactor that moves the latch out of the recorded status.
TEST(Decorator, RunOnceForcedTerminalLatches) {
  ActionTreeFactory factory;
  int ticks = 0;
  factory.registerSimpleAction("counter", [&ticks](TreeNode&) {
    ++ticks;
    return Status::Success;
  });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "RunOnce", "children": [ { "type": "counter" } ] }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();

  // Force Failure on the RunOnce node's entry tick only; nullopt thereafter.
  struct ForceOnceOnRoot : PreTickHook {
    const TreeNode* target = nullptr;
    bool fired = false;
    std::optional<Status> onPreTick(const TreeNode& node,
                                    uint64_t) noexcept override {
      if (!fired && &node == target) {
        fired = true;
        return Status::Failure;
      }
      return std::nullopt;
    }
  } hook;
  hook.target = tree.root();
  tree.setPreTickHook(&hook);

  EXPECT_EQ(tree.tickOnce(), Status::Failure);  // forced terminal, latched
  EXPECT_EQ(ticks, 0);  // tick() bypassed, child untouched
  EXPECT_EQ(tree.tickOnce(), Status::Failure);  // replayed from the latch
  EXPECT_EQ(ticks, 0);                          // child still never ticked
}

//--------------------------------------------------------------------
// Inverter

// A wrong implementation that only maps Success -> Failure (and passes Failure
// through) fails here.
TEST(Decorator, InverterFlipsFailureToSuccess) {
  Bag b;
  auto* inv = b.add<InverterNode>("inv", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  inv->setChild(a);
  EXPECT_EQ(inv->executeTick(), Status::Success);
}

// Running is not inverted: it passes through and the child is not halted.
TEST(Decorator, InverterPassesRunningThrough) {
  Bag b;
  auto* inv = b.add<InverterNode>("inv", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running};
  inv->setChild(a);
  EXPECT_EQ(inv->executeTick(), Status::Running);
  EXPECT_EQ(a->halts, 0);
}

//--------------------------------------------------------------------
// ForceSuccess / ForceFailure

// Running is not forced to Success.
TEST(Decorator, ForceSuccessPassesRunningThrough) {
  Bag b;
  auto* fs = b.add<ForceSuccessNode>("fs", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running};
  fs->setChild(a);
  EXPECT_EQ(fs->executeTick(), Status::Running);
  EXPECT_EQ(a->halts, 0);
}

TEST(Decorator, ForceFailureOnChildSuccess) {
  Bag b;
  auto* ff = b.add<ForceFailureNode>("ff", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  ff->setChild(a);
  EXPECT_EQ(ff->executeTick(), Status::Failure);
}

TEST(Decorator, ForceFailureOnChildFailure) {
  Bag b;
  auto* ff = b.add<ForceFailureNode>("ff", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  ff->setChild(a);
  EXPECT_EQ(ff->executeTick(), Status::Failure);
}

// Running is not forced to Failure.
TEST(Decorator, ForceFailurePassesRunningThrough) {
  Bag b;
  auto* ff = b.add<ForceFailureNode>("ff", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running};
  ff->setChild(a);
  EXPECT_EQ(ff->executeTick(), Status::Running);
  EXPECT_EQ(a->halts, 0);
}

//--------------------------------------------------------------------
// KeepRunningUntilFailure

// A succeeding child never completes the node: every tick returns Running and
// the child is re-ticked (fresh, from Idle) on each tick.
TEST(Decorator, KeepRunningUntilFailureStaysRunningWhileChildSucceeds) {
  Bag b;
  auto* keep = b.add<KeepRunningUntilFailureNode>("keep", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  keep->setChild(a);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 3);                // re-ticked every tick
  EXPECT_EQ(a->status(), Status::Idle);  // reset after each success
}

// Succeeds `successes` times (counted across halts), then returns `then`.
class SucceedsThen : public ActionNode {
 public:
  SucceedsThen(const std::string& n, const NodeConfig& c) : ActionNode(n, c) {}
  int successes = 0;
  Status then = Status::Running;
  int calls = 0;
  Status tick() override {
    ++calls;
    return (calls <= successes) ? Status::Success : then;
  }
};

// The first child failure ends the node with Failure (after any successes).
TEST(Decorator, KeepRunningUntilFailureFailsWhenChildFails) {
  Bag b;
  auto* keep = b.add<KeepRunningUntilFailureNode>("keep", cfg());
  auto* a = b.add<SucceedsThen>("a", cfg());
  a->successes = 2;
  a->then = Status::Failure;
  keep->setChild(a);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  EXPECT_EQ(keep->executeTick(), Status::Failure);
  EXPECT_EQ(keep->status(), Status::Failure);
  EXPECT_EQ(a->calls, 3);
}

// A Running child passes through without being halted.
TEST(Decorator, KeepRunningUntilFailurePassesRunningThrough) {
  Bag b;
  auto* keep = b.add<KeepRunningUntilFailureNode>("keep", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running};
  keep->setChild(a);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  EXPECT_EQ(a->halts, 0);
  EXPECT_EQ(a->status(), Status::Running);
}

TEST(Decorator, KeepRunningUntilFailureHaltHaltsRunningChild) {
  Bag b;
  auto* keep = b.add<KeepRunningUntilFailureNode>("keep", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running};
  keep->setChild(a);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  keep->halt();
  EXPECT_EQ(a->halts, 1);
  EXPECT_EQ(keep->status(), Status::Idle);
}

//--------------------------------------------------------------------
// Repeat

// A child failure ends the repeat at once: the remaining cycles are not run.
TEST(Decorator, RepeatFailsImmediatelyOnChildFailure) {
  Bag b;
  auto* rep = b.add<RepeatNode>("rep", cfgPorts({{"num_cycles", "3"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  rep->setChild(a);
  EXPECT_EQ(rep->executeTick(), Status::Failure);
  EXPECT_EQ(a->ticks, 1);  // not retried for the remaining cycles
}

// A Running child makes the node Running; the next tick continues the same
// cycle (Running does not count as a completed cycle).
TEST(Decorator, RepeatRunningChildContinuesOnNextTick) {
  Bag b;
  auto* rep = b.add<RepeatNode>("rep", cfgPorts({{"num_cycles", "1"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running, Status::Running, Status::Success};
  rep->setChild(a);
  EXPECT_EQ(rep->executeTick(), Status::Running);
  EXPECT_EQ(rep->executeTick(), Status::Running);
  EXPECT_EQ(rep->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 3);
}

// Without the port the child runs exactly once.
TEST(Decorator, RepeatDefaultsToOneCycle) {
  Bag b;
  auto* rep = b.add<RepeatNode>("rep", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  rep->setChild(a);
  EXPECT_EQ(rep->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
}

// -1 never completes on success: after 50 successes the node is still going
// (Running here because the child eventually reports Running).
TEST(Decorator, RepeatMinusOneIsInfinite) {
  Bag b;
  auto* rep = b.add<RepeatNode>("rep", cfgPorts({{"num_cycles", "-1"}}));
  auto* a = b.add<SucceedsThen>("a", cfg());
  a->successes = 50;  // then Running
  rep->setChild(a);
  EXPECT_EQ(rep->executeTick(), Status::Running);
  EXPECT_EQ(a->calls, 51);  // 50 successes, then the Running tick
}

//--------------------------------------------------------------------
// RetryUntilSuccessful

// Without the port there is a single attempt: one failure is final.
TEST(Decorator, RetryDefaultsToOneAttempt) {
  Bag b;
  auto* retry = b.add<RetryNode>("retry", cfg());
  auto* a = b.add<FailsThenSucceeds>("a", cfg());
  a->threshold = 1;  // would succeed on a second attempt
  retry->setChild(a);
  EXPECT_EQ(retry->executeTick(), Status::Failure);
  EXPECT_EQ(a->calls, 1);
}

TEST(Decorator, RetryMinusOneIsInfinite) {
  Bag b;
  auto* retry = b.add<RetryNode>("retry", cfgPorts({{"num_attempts", "-1"}}));
  auto* a = b.add<FailsThenSucceeds>("a", cfg());
  a->threshold = 50;
  retry->setChild(a);
  EXPECT_EQ(retry->executeTick(), Status::Success);
  EXPECT_EQ(a->calls, 51);
}

// A Running child does not consume an attempt: with 2 attempts, the sequence
// Running / Failure / Running / Failure spans three ticks before exhaustion.
TEST(Decorator, RetryRunningChildDoesNotConsumeAttempt) {
  Bag b;
  auto* retry = b.add<RetryNode>("retry", cfgPorts({{"num_attempts", "2"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running, Status::Failure};  // restarts after each halt
  retry->setChild(a);
  EXPECT_EQ(retry->executeTick(), Status::Running);  // attempt 1 in progress
  EXPECT_EQ(retry->executeTick(),
            Status::Running);  // attempt 1 fails, 2 starts
  EXPECT_EQ(retry->executeTick(),
            Status::Failure);  // attempt 2 fails: exhausted
  EXPECT_EQ(a->ticks, 4);
}

//--------------------------------------------------------------------
// RunOnce under a reactive parent

// A reactive parent halts its other children whenever one is Running or the
// sequence fails. A completed RunOnce keeps its latch across those halts, so
// when the condition flips back the latched result is replayed and the child
// does not run again.
TEST(Decorator, RunOnceKeepsLatchWhenReactiveParentHalts) {
  Bag b;
  auto* rs = b.add<ReactiveSequenceNode>("rs", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  once->setChild(a);
  rs->addChild(cond);
  rs->addChild(once);

  cond->script = {Status::Success};
  EXPECT_EQ(rs->executeTick(),
            Status::Success);  // RunOnce completes, then halted
  EXPECT_EQ(a->ticks, 1);
  cond->script = {Status::Failure};
  cond->idx = 0;
  EXPECT_EQ(rs->executeTick(),
            Status::Failure);  // condition flips; RunOnce halted
  EXPECT_EQ(once->status(), Status::Success);  // latch survives the halt
  cond->script = {Status::Success};
  cond->idx = 0;
  EXPECT_EQ(rs->executeTick(), Status::Success);  // re-selected: replays
  EXPECT_EQ(a->ticks, 1);                         // child never re-run
}

//--------------------------------------------------------------------
// Delay port parsing

// A value outside the int range reads as 0 (like absent/non-integer), so the
// child is ticked on the entry tick instead of waiting (or throwing).
TEST(Decorator, DelayOutOfRangePortIsDefault) {
  Bag b;
  auto* delay =
      b.add<DelayNode>("delay", cfgPorts({{"delay_msec", "99999999999"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  delay->setChild(a);
  EXPECT_EQ(delay->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
}

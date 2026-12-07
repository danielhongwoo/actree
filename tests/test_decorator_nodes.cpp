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

// Standalone nodes read the steady clock; a large delay is always still waiting
// during a test, so no sleeping is needed. Elapsed-time tests: test_time.cpp.
constexpr int kLongDelayMsec = 60000;

// delay_msec 0 ends the wait on the entry tick.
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
  EXPECT_EQ(delay->executeTick(), Status::Running);
  EXPECT_EQ(delay->status(), Status::Running);
  EXPECT_EQ(delay->executeTick(), Status::Running);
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
            0);  // child never ticked, so not halted
  EXPECT_EQ(delay->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 0);
}

// Once the wait is over and the child is Running, halt() halts the child.
TEST(Decorator, DelayHaltHaltsRunningChild) {
  Bag b;
  auto* delay = b.add<DelayNode>("delay", cfgPorts({{"delay_msec", "0"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running};
  delay->setChild(a);
  EXPECT_EQ(delay->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 1);
  delay->halt();
  EXPECT_EQ(a->halts, 1);
  EXPECT_EQ(delay->status(), Status::Idle);
}

// RunOnce replays its child's terminal status without ticking the child again.
TEST(Decorator, RunOnceRunsChildOnceThenReplaysSuccess) {
  Bag b;
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  once->setChild(a);
  EXPECT_EQ(once->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
  EXPECT_EQ(once->status(), Status::Success);
  EXPECT_EQ(once->executeTick(), Status::Success);
  EXPECT_EQ(once->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
}

// A latched Failure replays as Failure.
TEST(Decorator, RunOnceLatchesFailure) {
  Bag b;
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  once->setChild(a);
  EXPECT_EQ(once->executeTick(), Status::Failure);
  EXPECT_EQ(once->executeTick(), Status::Failure);
  EXPECT_EQ(a->ticks, 1);
}

// Running is not "completed": the child is ticked until it is terminal.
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
  EXPECT_EQ(once->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 3);
}

// halt() on a completed RunOnce is a no-op: the latch is kept (not reset to
// Idle) and the child is not halted.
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
  EXPECT_EQ(a->halts, 0);
  EXPECT_EQ(once->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
}

// halt() while the first run is in progress resets the node to Idle and halts
// the running child; a later entry starts over.
TEST(Decorator, RunOnceInProgressHaltResetsAndReenters) {
  Bag b;
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running, Status::Success};
  once->setChild(a);
  EXPECT_EQ(once->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 1);
  once->halt();
  EXPECT_EQ(once->status(), Status::Idle);
  EXPECT_EQ(a->halts, 1);
  EXPECT_EQ(once->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 2);
}

// A terminal result forced through the pre-tick hook latches like a real
// completion (core spec RunOnce: a forced result counts the same).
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

  EXPECT_EQ(tree.tickOnce(), Status::Failure);
  EXPECT_EQ(ticks, 0);
  EXPECT_EQ(tree.tickOnce(), Status::Failure);
  EXPECT_EQ(ticks, 0);
}

//--------------------------------------------------------------------
// Inverter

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

// A succeeding child never completes the node: each tick returns Running and
// re-ticks the child from Idle.
TEST(Decorator, KeepRunningUntilFailureStaysRunningWhileChildSucceeds) {
  Bag b;
  auto* keep = b.add<KeepRunningUntilFailureNode>("keep", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  keep->setChild(a);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  EXPECT_EQ(keep->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 3);
  EXPECT_EQ(a->status(), Status::Idle);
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

// -1 never completes on success: still going after 50 successes.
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
  EXPECT_EQ(retry->executeTick(), Status::Running);
  EXPECT_EQ(retry->executeTick(), Status::Running);  // attempt 2 starts
  EXPECT_EQ(retry->executeTick(), Status::Failure);  // exhausted
  EXPECT_EQ(a->ticks, 4);
}

//--------------------------------------------------------------------
// RunOnce under a reactive parent

// A completed RunOnce keeps its latch across halts by a reactive parent, so the
// child does not run again when the condition flips back.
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

// A value outside the int range reads as 0 (no throw), so the child ticks on
// entry.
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

#include <gtest/gtest.h>

#include <optional>

#include "test_helpers.h"

TEST(Sequence, AllChildrenSuccessReturnsSuccess) {
  Bag b;
  auto* seq = b.add<SequenceNode>("seq", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Success};
  seq->addChild(a);
  seq->addChild(c);
  EXPECT_EQ(seq->executeTick(), Status::Success);
}

TEST(Sequence, ChildFailureReturnsFailure) {
  Bag b;
  auto* seq = b.add<SequenceNode>("seq", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Failure};
  seq->addChild(a);
  seq->addChild(c);
  EXPECT_EQ(seq->executeTick(), Status::Failure);
}

TEST(Sequence, RemembersRunningPosition) {
  Bag b;
  auto* seq = b.add<SequenceNode>("seq", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Running, Status::Success};
  c->script = {Status::Success};
  seq->addChild(a);
  seq->addChild(c);
  EXPECT_EQ(seq->executeTick(), Status::Running);
  EXPECT_EQ(c->ticks, 0);
  EXPECT_EQ(seq->executeTick(), Status::Success);
  EXPECT_EQ(c->ticks, 1);
}

TEST(Sequence, ResetsOnFailure) {
  // Plain Sequence re-ticks earlier children after a failure restart.
  Bag b;
  auto* seq = b.add<SequenceNode>("seq", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Failure};
  seq->addChild(a);
  seq->addChild(c);
  seq->executeTick();
  seq->executeTick();
  EXPECT_EQ(a->ticks, 2);
}

TEST(SequenceWithMemory, KeepsProgressOnFailure) {
  // Does NOT re-tick already-succeeded children on retry.
  Bag b;
  auto* seq = b.add<SequenceWithMemoryNode>("seq", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Failure};
  seq->addChild(a);
  seq->addChild(c);
  seq->executeTick();
  seq->executeTick();
  EXPECT_EQ(a->ticks, 1);
  EXPECT_EQ(c->ticks, 2);
}

TEST(Fallback, SucceedsOnFirstSuccess) {
  Bag b;
  auto* fb = b.add<FallbackNode>("fb", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Success};
  fb->addChild(a);
  fb->addChild(c);
  EXPECT_EQ(fb->executeTick(), Status::Success);
}

TEST(Fallback, FailsWhenAllFail) {
  Bag b;
  auto* fb = b.add<FallbackNode>("fb", cfg());
  auto* x = b.add<Scripted>("x", cfg());
  auto* y = b.add<Scripted>("y", cfg());
  x->script = {Status::Failure};
  y->script = {Status::Failure};
  fb->addChild(x);
  fb->addChild(y);
  EXPECT_EQ(fb->executeTick(), Status::Failure);
}

TEST(ReactiveSequence, ReevaluatesFromStart) {
  Bag b;
  auto* rs = b.add<ReactiveSequenceNode>("rs", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Running, Status::Success};
  rs->addChild(a);
  rs->addChild(c);
  EXPECT_EQ(rs->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 1);
  EXPECT_EQ(rs->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 2);
}

TEST(Parallel, AllSuccess) {
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Success};
  par->addChild(a);
  par->addChild(c);
  EXPECT_EQ(par->executeTick(), Status::Success);
}

// The default failure_count (1) fails the node on any one failure.
TEST(Parallel, DefaultFailureCountOneFailsOnAnyFailure) {
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfg());
  auto* x = b.add<Scripted>("x", cfg());
  auto* y = b.add<Scripted>("y", cfg());
  x->script = {Status::Success};
  y->script = {Status::Failure};
  par->addChild(x);
  par->addChild(y);
  EXPECT_EQ(par->executeTick(), Status::Failure);
}

TEST(ParallelAll, AllSuccessOnFirstTick) {
  // All-synchronous children decide on the first tick (no extra Running tick).
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(), Status::Success);
}

TEST(ParallelAll, DefaultFailsOnAnyOneFailure) {
  // Default failure_count=1: any single failure fails (after all have run).
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Failure};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(), Status::Failure);
}

TEST(ParallelAll, WaitsForAllNoShortCircuitNoEarlyHalt) {
  // A fails while C is still Running: stay Running (no short-circuit), do not
  // halt A; the verdict comes once C finishes.
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Running, Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(), Status::Running);
  EXPECT_EQ(a->halts, 0);
  EXPECT_EQ(a->ticks, 1);
  EXPECT_EQ(pa->executeTick(), Status::Failure);
  EXPECT_EQ(a->ticks, 1);
}

TEST(ParallelAll, FailureThresholdReached) {
  // failure_count=2 with 2 of 3 children failing -> Failure (2 >= 2).
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfgPorts({{"failure_count", "2"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Failure};
  d->script = {Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  pa->addChild(d);
  EXPECT_EQ(pa->executeTick(), Status::Failure);
}

TEST(ParallelAll, FailureThresholdNotReached) {
  // failure_count=2 with only 1 of 3 children failing -> Success (1 < 2).
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfgPorts({{"failure_count", "2"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Success};
  d->script = {Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  pa->addChild(d);
  EXPECT_EQ(pa->executeTick(), Status::Success);
}

// failure_count=-1 means all children must fail: two of three is not enough.
TEST(ParallelAll, NegativeOneMeansAllMustFail) {
  for (const Status last : {Status::Success, Status::Failure}) {
    Bag b;
    auto* pa =
        b.add<ParallelAllNode>("pa", cfgPorts({{"failure_count", "-1"}}));
    auto* a = b.add<Scripted>("a", cfg());
    auto* c = b.add<Scripted>("c", cfg());
    auto* d = b.add<Scripted>("d", cfg());
    a->script = {Status::Failure};
    c->script = {Status::Failure};
    d->script = {last};
    pa->addChild(a);
    pa->addChild(c);
    pa->addChild(d);
    EXPECT_EQ(pa->executeTick(),
              last == Status::Failure ? Status::Failure : Status::Success);
  }
}

// failure_count=0 clamps up to 1; an unclamped 0 would fail even with no
// failures (0 >= 0).
TEST(ParallelAll, ThresholdClampedLowToOne) {
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfgPorts({{"failure_count", "0"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(), Status::Success);
}

// failure_count=5 with 3 children clamps down to 3; unclamped, all-fail could
// never reach 5 and the node would succeed.
TEST(ParallelAll, ThresholdClampedHighToChildCount) {
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfgPorts({{"failure_count", "5"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Failure};
  d->script = {Status::Failure};
  pa->addChild(a);
  pa->addChild(c);
  pa->addChild(d);
  EXPECT_EQ(pa->executeTick(), Status::Failure);
}

TEST(ParallelAll, NonIntegerPortReadsAsDefault) {
  // A non-integer failure_count falls back to the default (1).
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfgPorts({{"failure_count", "abc"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(), Status::Failure);
}

TEST(ParallelAll, ResetsAndRerunsOnReentry) {
  // After a verdict the node resets all children, so a later tick re-runs them.
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(), Status::Success);
  EXPECT_EQ(pa->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 2);
  EXPECT_EQ(c->ticks, 2);
}

TEST(ParallelAll, HaltResetsRunningChildren) {
  // halt() while children are Running halts them and resets the node to Idle.
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Running, Status::Success};
  c->script = {Status::Running, Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(), Status::Running);
  pa->halt();
  EXPECT_EQ(a->halts, 1);
  EXPECT_EQ(c->halts, 1);
  EXPECT_EQ(pa->status(), Status::Idle);
  pa->executeTick();
  EXPECT_EQ(a->ticks, 2);
}

TEST(ParallelAll, SingleChildRelaysResult) {
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  pa->addChild(a);
  EXPECT_EQ(pa->executeTick(), Status::Failure);
}

TEST(ParallelAll, NegativeThresholdAllButOne) {
  // failure_count=-2 with 3 children resolves to "all but one" = threshold 2.
  Bag b;
  auto* tolerated =
      b.add<ParallelAllNode>("tolerated", cfgPorts({{"failure_count", "-2"}}));
  auto* a1 = b.add<Scripted>("a1", cfg());
  auto* c1 = b.add<Scripted>("c1", cfg());
  auto* d1 = b.add<Scripted>("d1", cfg());
  a1->script = {Status::Failure};
  c1->script = {Status::Success};
  d1->script = {Status::Success};
  tolerated->addChild(a1);
  tolerated->addChild(c1);
  tolerated->addChild(d1);
  EXPECT_EQ(tolerated->executeTick(), Status::Success);  // 1 failure < 2

  auto* tripped =
      b.add<ParallelAllNode>("tripped", cfgPorts({{"failure_count", "-2"}}));
  auto* a2 = b.add<Scripted>("a2", cfg());
  auto* c2 = b.add<Scripted>("c2", cfg());
  auto* d2 = b.add<Scripted>("d2", cfg());
  a2->script = {Status::Failure};
  c2->script = {Status::Failure};
  d2->script = {Status::Success};
  tripped->addChild(a2);
  tripped->addChild(c2);
  tripped->addChild(d2);
  EXPECT_EQ(tripped->executeTick(), Status::Failure);  // 2 failures >= 2
}

TEST(ParallelAll, VerdictRecomputedPerRound) {
  // The verdict must reflect this round's failures, not the previous round's.
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<FailsThenSucceeds>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->threshold = 1;  // fails on round 1, then succeeds
  c->script = {Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(), Status::Failure);
  EXPECT_EQ(pa->executeTick(), Status::Success);
}

namespace {
// Counts the ticks a node receives (consulted before every executeTick()).
struct CountingHook : PreTickHook {
  const TreeNode* target = nullptr;
  int calls = 0;
  std::optional<Status> onPreTick(const TreeNode& node,
                                  uint64_t) noexcept override {
    if (&node == target) {
      ++calls;
    }
    return std::nullopt;
  }
};
}  // namespace

// A RunOnce child keeps its terminal status across the parent's reset, so the
// per-round completion record must not come from the child's status(): each
// round ticks it once.
TEST(Parallel, TerminalStatusAcrossRoundsStillTickedEachRound) {
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfg());
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* leaf = b.add<Scripted>("leaf", cfg());
  leaf->script = {Status::Success};
  once->setChild(leaf);
  par->addChild(once);
  CountingHook hook;
  hook.target = once;
  TreeInstrumentation instr;
  instr.pre_tick = &hook;
  once->setInstrumentation(&instr);
  EXPECT_EQ(par->executeTick(), Status::Success);
  EXPECT_EQ(par->executeTick(), Status::Success);  // replayed result
  EXPECT_EQ(hook.calls, 2);
  EXPECT_EQ(leaf->ticks, 1);
}

// A finished child is not re-ticked within a round while a sibling is Running.
TEST(Parallel, FinishedChildNotReTickedWithinRound) {
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* r = b.add<Scripted>("r", cfg());
  a->script = {Status::Success};
  r->script = {Status::Running, Status::Success};
  par->addChild(a);
  par->addChild(r);
  EXPECT_EQ(par->executeTick(), Status::Running);
  EXPECT_EQ(par->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);
  EXPECT_EQ(r->ticks, 2);
}

// halt() mid-round forgets which children finished: the child is ticked again.
TEST(Parallel, HaltMidRoundForgetsFinishedChildren) {
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* r = b.add<Scripted>("r", cfg());
  a->script = {Status::Success};
  r->script = {Status::Running};
  par->addChild(a);
  par->addChild(r);
  EXPECT_EQ(par->executeTick(), Status::Running);
  par->halt();
  EXPECT_EQ(par->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 2);
}

TEST(ParallelAll, HaltMidRoundForgetsFinishedChildren) {
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* r = b.add<Scripted>("r", cfg());
  a->script = {Status::Success};
  r->script = {Status::Running};
  pa->addChild(a);
  pa->addChild(r);
  EXPECT_EQ(pa->executeTick(), Status::Running);
  pa->halt();
  EXPECT_EQ(pa->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 2);
}

namespace {
// Adds a child behind addChild()'s back, so the per-child flags are not sized.
template <typename Base>
struct BypassAddChild : Base {
  using Base::Base;
  void addRaw(TreeNode* child) { this->children_.push_back(child); }
};
}  // namespace

TEST(Parallel, ChildAddedWithoutAddChildIsLogicError) {
  Bag b;
  auto* par = b.add<BypassAddChild<ParallelNode>>("par", cfg());
  par->addRaw(b.add<Scripted>("a", cfg()));
  EXPECT_THROW(par->executeTick(), LogicError);
}

TEST(ParallelAll, ChildAddedWithoutAddChildIsLogicError) {
  Bag b;
  auto* pa = b.add<BypassAddChild<ParallelAllNode>>("pa", cfg());
  pa->addRaw(b.add<Scripted>("a", cfg()));
  EXPECT_THROW(pa->executeTick(), LogicError);
}

TEST(ParallelAll, TerminalStatusAcrossRoundsStillTickedEachRound) {
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* once = b.add<RunOnceNode>("once", cfg());
  auto* leaf = b.add<Scripted>("leaf", cfg());
  leaf->script = {Status::Failure};
  once->setChild(leaf);
  pa->addChild(once);
  CountingHook hook;
  hook.target = once;
  TreeInstrumentation instr;
  instr.pre_tick = &hook;
  once->setInstrumentation(&instr);
  EXPECT_EQ(pa->executeTick(), Status::Failure);
  EXPECT_EQ(pa->executeTick(), Status::Failure);  // replayed result
  EXPECT_EQ(hook.calls, 2);
  EXPECT_EQ(leaf->ticks, 1);
}

TEST(IfThenElse, RunsThenOnConditionSuccess) {
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Success};
  then_b->script = {Status::Success};
  else_b->script = {Status::Failure};
  ite->addChild(cond);
  ite->addChild(then_b);
  ite->addChild(else_b);
  EXPECT_EQ(ite->executeTick(), Status::Success);
  EXPECT_EQ(then_b->ticks, 1);
  EXPECT_EQ(else_b->ticks, 0);
}

TEST(IfThenElse, RunsElseOnConditionFailure) {
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Failure};
  then_b->script = {Status::Success};
  else_b->script = {Status::Success};
  ite->addChild(cond);
  ite->addChild(then_b);
  ite->addChild(else_b);
  EXPECT_EQ(ite->executeTick(), Status::Success);
  EXPECT_EQ(then_b->ticks, 0);
  EXPECT_EQ(else_b->ticks, 1);
}

TEST(IfThenElse, NoElseFailsOnConditionFailure) {
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  cond->script = {Status::Failure};
  then_b->script = {Status::Success};
  ite->addChild(cond);
  ite->addChild(then_b);
  EXPECT_EQ(ite->executeTick(), Status::Failure);
  EXPECT_EQ(then_b->ticks, 0);
}

TEST(IfThenElse, LatchesBranchAndDoesNotRetickCondition) {
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Success};
  then_b->script = {Status::Running, Status::Success};
  else_b->script = {Status::Failure};
  ite->addChild(cond);
  ite->addChild(then_b);
  ite->addChild(else_b);
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(ite->executeTick(), Status::Success);
  EXPECT_EQ(cond->ticks, 1);  // not re-ticked while latched
  // After completion the condition is re-evaluated.
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(cond->ticks, 2);
}

TEST(Switch, SelectsMatchingCaseAndDefault) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"variable", "{v}"}, {"case_1", "a"}, {"case_2", "b"}};
  auto* sw = b.add<SwitchNode>("sw", c);
  auto* ca = b.add<Scripted>("ca", cfg());
  auto* cb = b.add<Scripted>("cb", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  ca->script = {Status::Success};
  cb->script = {Status::Success};
  def->script = {Status::Success};
  sw->addChild(ca);
  sw->addChild(cb);
  sw->addChild(def);

  EXPECT_TRUE(bb->set<std::string>("v", "b"));
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(cb->ticks, 1);
  EXPECT_EQ(ca->ticks, 0);
  EXPECT_EQ(def->ticks, 0);

  // No match -> default.
  EXPECT_TRUE(bb->set<std::string>("v", "zzz"));
  sw->executeTick();
  EXPECT_EQ(def->ticks, 1);
}

TEST(IfThenElse, ConditionRunningDefersDecision) {
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  cond->script = {Status::Running, Status::Success};
  then_b->script = {Status::Success};
  ite->addChild(cond);
  ite->addChild(then_b);
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(then_b->ticks, 0);
  EXPECT_EQ(ite->executeTick(), Status::Success);
  EXPECT_EQ(then_b->ticks, 1);
}

TEST(IfThenElse, HaltClearsLatch) {
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  cond->script = {Status::Success};
  then_b->script = {Status::Running};
  ite->addChild(cond);
  ite->addChild(then_b);
  EXPECT_EQ(ite->executeTick(), Status::Running);
  ite->halt();
  EXPECT_EQ(then_b->halts, 1);
  EXPECT_EQ(ite->status(), Status::Idle);
  // After halt the condition is evaluated again.
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(cond->ticks, 2);
}

TEST(IfThenElse, ResetsStatefulConditionToIdle) {
  // After a full run the stateful condition must be reset so the next run
  // re-enters onStart rather than returning a stale terminal status.
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<RunOnce>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  then_b->script = {Status::Success};
  ite->addChild(cond);
  ite->addChild(then_b);
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(ite->executeTick(), Status::Success);
  EXPECT_EQ(cond->started, 1);
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(cond->started, 2);
}

TEST(IfThenElse, ElseBranchRunsAcrossTicks) {
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Failure};
  then_b->script = {Status::Success};
  else_b->script = {Status::Running, Status::Success};
  ite->addChild(cond);
  ite->addChild(then_b);
  ite->addChild(else_b);
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(ite->executeTick(), Status::Success);
  EXPECT_EQ(cond->ticks, 1);  // not re-ticked while else is latched
  EXPECT_EQ(then_b->ticks, 0);
}

// A child that retains its terminal result (a StatefulActionNode) must be reset
// when Switch returns a terminal status, so re-selecting it runs onStart()
// again instead of replaying the old result.
TEST(Switch, TerminalResultResetsSelectedChildSoItRerunsOnReselection) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"variable", "{v}"}, {"case_1", "a"}};
  auto* sw = b.add<SwitchNode>("sw", c);
  auto* ca = b.add<RunOnce>("ca", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  def->script = {Status::Success};
  sw->addChild(ca);
  sw->addChild(def);
  EXPECT_TRUE(bb->set<std::string>("v", "a"));
  EXPECT_EQ(sw->executeTick(), Status::Running);
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(ca->status(), Status::Idle);  // reset on the terminal result
  EXPECT_EQ(sw->executeTick(), Status::Running);
  EXPECT_EQ(ca->started, 2);
}

TEST(Switch, ReselectsSameCaseAfterTerminalResult) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"variable", "{v}"}, {"case_1", "a"}};
  auto* sw = b.add<SwitchNode>("sw", c);
  auto* ca = b.add<Scripted>("ca", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  ca->script = {Status::Success};
  def->script = {Status::Success};
  sw->addChild(ca);
  sw->addChild(def);
  EXPECT_TRUE(bb->set<std::string>("v", "a"));
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(ca->ticks, 2);
}

TEST(Switch, HaltResetsRunningChild) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"variable", "{v}"}, {"case_1", "a"}};
  auto* sw = b.add<SwitchNode>("sw", c);
  auto* ca = b.add<Scripted>("ca", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  ca->script = {Status::Running};
  def->script = {Status::Success};
  sw->addChild(ca);
  sw->addChild(def);
  EXPECT_TRUE(bb->set<std::string>("v", "a"));
  EXPECT_EQ(sw->executeTick(), Status::Running);
  sw->halt();
  EXPECT_EQ(ca->halts, 1);
  EXPECT_EQ(sw->status(), Status::Idle);
}

TEST(Switch, ReactiveHaltsRunningChildWhenVariableChanges) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"variable", "{v}"}, {"case_1", "a"}, {"case_2", "b"}};
  auto* sw = b.add<SwitchNode>("sw", c);
  auto* ca = b.add<Scripted>("ca", cfg());
  auto* cb = b.add<Scripted>("cb", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  ca->script = {Status::Running};
  cb->script = {Status::Success};
  def->script = {Status::Success};
  sw->addChild(ca);
  sw->addChild(cb);
  sw->addChild(def);

  EXPECT_TRUE(bb->set<std::string>("v", "a"));
  EXPECT_EQ(sw->executeTick(), Status::Running);
  EXPECT_EQ(ca->halts, 0);
  EXPECT_TRUE(bb->set<std::string>("v", "b"));
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(ca->halts, 1);  // the previously running case is halted
  EXPECT_EQ(cb->ticks, 1);
}

TEST(WhileDoElse, RunsDoOnConditionSuccess) {
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Success};
  do_b->script = {Status::Success};
  else_b->script = {Status::Failure};
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Success);
  EXPECT_EQ(do_b->ticks, 1);
  EXPECT_EQ(else_b->ticks, 0);
}

TEST(WhileDoElse, RunsElseOnConditionFailure) {
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Failure};
  do_b->script = {Status::Success};
  else_b->script = {Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Success);
  EXPECT_EQ(do_b->ticks, 0);
  EXPECT_EQ(else_b->ticks, 1);
}

TEST(WhileDoElse, NoElseFailsOnConditionFailure) {
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  cond->script = {Status::Failure};
  do_b->script = {Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Failure);
  EXPECT_EQ(do_b->ticks, 0);
}

TEST(WhileDoElse, ReEvaluatesConditionEveryTick) {
  // Unlike IfThenElse, the condition is not latched while `do` keeps running.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  cond->script = {Status::Success};
  do_b->script = {Status::Running, Status::Running, Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(wde->executeTick(), Status::Success);
  EXPECT_EQ(cond->ticks, 3);
  EXPECT_EQ(do_b->ticks, 3);
}

TEST(WhileDoElse, ConditionFlipHaltsRunningDoAndRunsElse) {
  // A running `do` is halted when the condition flips; `else` runs that tick.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Success, Status::Failure};
  do_b->script = {Status::Running};
  else_b->script = {Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(do_b->halts, 0);
  EXPECT_EQ(wde->executeTick(), Status::Success);
  EXPECT_EQ(do_b->halts, 1);
  EXPECT_EQ(else_b->ticks, 1);
}

TEST(WhileDoElse, TwoChildConditionFlipHaltsRunningDo) {
  // Without an else, the flip halts the running `do` and returns Failure.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  cond->script = {Status::Success, Status::Failure};
  do_b->script = {Status::Running};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(wde->executeTick(), Status::Failure);
  EXPECT_EQ(do_b->halts, 1);
}

TEST(WhileDoElse, ConditionRunningDefersDecision) {
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  cond->script = {Status::Running, Status::Success};
  do_b->script = {Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(do_b->ticks, 0);
  EXPECT_EQ(wde->executeTick(), Status::Success);
  EXPECT_EQ(do_b->ticks, 1);
}

TEST(WhileDoElse, ResetsStatefulConditionToIdleAfterTerminal) {
  // After a terminal result the stateful condition is reset, so the next run
  // re-enters onStart rather than a stale status.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<RunOnce>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  do_b->script = {Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(wde->executeTick(), Status::Success);
  EXPECT_EQ(cond->started, 1);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(cond->started, 2);
}

TEST(WhileDoElse, HaltResetsRunningChildren) {
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  cond->script = {Status::Success};
  do_b->script = {Status::Running};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  wde->halt();
  EXPECT_EQ(do_b->halts, 1);
  EXPECT_EQ(wde->status(), Status::Idle);
  // After halt the condition is evaluated again.
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(cond->ticks, 2);
}

TEST(WhileDoElse, ConditionFlipHaltsRunningElseAndRunsDo) {
  // Mirror case: a running `else` is halted when the condition flips back to
  // Success; `do` runs that tick.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Failure, Status::Success};
  do_b->script = {Status::Success};
  else_b->script = {Status::Running};
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(else_b->halts, 0);
  EXPECT_EQ(wde->executeTick(), Status::Success);
  EXPECT_EQ(else_b->halts, 1);
  EXPECT_EQ(do_b->ticks, 1);
}

TEST(WhileDoElse, PropagatesDoFailureAndResets) {
  // A `do` Failure propagates and all children are reset to Idle.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Success};
  do_b->script = {Status::Failure};
  else_b->script = {Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Failure);
  EXPECT_EQ(else_b->ticks, 0);
  EXPECT_EQ(do_b->halts, 1);
}

TEST(WhileDoElse, ElseRunsAcrossTicksReEvaluatingCondition) {
  // Else-side mirror of ReEvaluatesConditionEveryTick.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Failure};
  do_b->script = {Status::Success};
  else_b->script = {Status::Running, Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(wde->executeTick(), Status::Success);
  EXPECT_EQ(cond->ticks, 2);
  EXPECT_EQ(else_b->ticks, 2);
  EXPECT_EQ(do_b->ticks, 0);
}

TEST(TryCatch, AllTrySucceedReturnsSuccessCatchNotTicked) {
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* try_b = b.add<Scripted>("try_b", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Success};
  try_b->script = {Status::Success};
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(try_b);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Success);
  EXPECT_EQ(try_b->ticks, 1);
  EXPECT_EQ(catch_c->ticks, 0);
}

TEST(TryCatch, TryFailureRunsCatchSameTick) {
  // A synchronous try failure runs the catch in the same tick.
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Failure};
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Failure);
  EXPECT_EQ(try_a->ticks, 1);
  EXPECT_EQ(catch_c->ticks, 1);
  // The catch returned Success, yet the node reports Failure.
}

TEST(TryCatch, RunningCatchKeepsNodeRunningThenFailure) {
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Failure};
  catch_c->script = {Status::Running, Status::Success};
  tc->addChild(try_a);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Running);
  EXPECT_EQ(tc->executeTick(), Status::Failure);
  EXPECT_EQ(try_a->ticks, 1);  // not re-ticked during catch
}

TEST(TryCatch, RunningTryChildThenFailureRoutesToCatch) {
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Running, Status::Failure};
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Running);
  EXPECT_EQ(catch_c->ticks, 0);
  EXPECT_EQ(tc->executeTick(), Status::Failure);
  EXPECT_EQ(try_a->ticks, 2);
  EXPECT_EQ(catch_c->ticks, 1);
}

TEST(TryCatch, LaterTryChildrenNotTickedAfterFailure) {
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* try_b = b.add<Scripted>("try_b", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Failure};
  try_b->script = {Status::Success};
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(try_b);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Failure);
  EXPECT_EQ(try_b->ticks, 0);
  EXPECT_EQ(catch_c->ticks, 1);
}

TEST(TryCatch, AdvancesThroughTrySuccessThenCatchOnLaterFailure) {
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* try_b = b.add<Scripted>("try_b", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Success};
  try_b->script = {Status::Failure};
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(try_b);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Failure);
  EXPECT_EQ(try_a->ticks, 1);
  EXPECT_EQ(try_b->ticks, 1);
  EXPECT_EQ(catch_c->ticks, 1);
}

TEST(TryCatch, ReentryRestartsAtTryBody) {
  // After a failure routed through the catch, the next round restarts at the
  // try body (latch cleared) and the catch is not ticked again.
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<FailsThenSucceeds>("try_a", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->threshold = 1;  // fails round 1, then succeeds
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Failure);
  EXPECT_EQ(tc->executeTick(), Status::Success);
  EXPECT_EQ(catch_c->ticks, 1);
}

TEST(TryCatch, HaltResetsRunningTryChild) {
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Running, Status::Success};
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Running);
  tc->halt();
  EXPECT_EQ(try_a->halts, 1);
  EXPECT_EQ(tc->status(), Status::Idle);
  tc->executeTick();
  EXPECT_EQ(try_a->ticks, 2);
  EXPECT_EQ(catch_c->ticks, 0);
  EXPECT_EQ(catch_c->halts, 0);
}

TEST(TryCatch, HaltInCatchPhaseResetsAndClearsLatch) {
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Failure};
  catch_c->script = {Status::Running, Status::Success};
  tc->addChild(try_a);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Running);  // in the catch phase
  tc->halt();
  EXPECT_EQ(catch_c->halts, 1);
  EXPECT_EQ(tc->status(), Status::Idle);
  tc->executeTick();  // restarts at the try body (latch cleared)
  EXPECT_EQ(try_a->ticks, 2);
  EXPECT_EQ(catch_c->ticks, 2);
}

TEST(TryCatch, RemembersTryPositionAcrossTicks) {
  // While a later try child is Running, the earlier (succeeded) one is not
  // re-ticked.
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* try_b = b.add<Scripted>("try_b", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Success};
  try_b->script = {Status::Running, Status::Success};
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(try_b);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Running);
  EXPECT_EQ(tc->executeTick(), Status::Success);
  EXPECT_EQ(try_a->ticks, 1);
  EXPECT_EQ(try_b->ticks, 2);
  EXPECT_EQ(catch_c->ticks, 0);
}

TEST(Sequence, ChildFailureIsImmediateLaterChildNotTicked) {
  Bag b;
  auto* seq = b.add<SequenceNode>("seq", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Success};
  seq->addChild(a);
  seq->addChild(c);
  EXPECT_EQ(seq->executeTick(), Status::Failure);
  EXPECT_EQ(c->ticks, 0);  // catches: ticking every child before deciding
}

TEST(Fallback, ChildSuccessIsImmediateLaterChildNotTicked) {
  Bag b;
  auto* fb = b.add<FallbackNode>("fb", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Failure};
  fb->addChild(a);
  fb->addChild(c);
  EXPECT_EQ(fb->executeTick(), Status::Success);
  EXPECT_EQ(c->ticks, 0);  // catches: ticking every child before deciding
}

TEST(Fallback, RemembersRunningPosition) {
  Bag b;
  auto* fb = b.add<FallbackNode>("fb", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Running, Status::Success};
  d->script = {Status::Success};
  fb->addChild(a);
  fb->addChild(c);
  fb->addChild(d);
  EXPECT_EQ(fb->executeTick(), Status::Running);
  EXPECT_EQ(d->ticks, 0);
  EXPECT_EQ(fb->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 1);  // catches: re-evaluating from the start (reactive)
  EXPECT_EQ(d->ticks, 0);  // catches: reaching past the Running child
}

namespace {
// Scripted whose script position survives halt(): a reactive parent halts the
// non-Running siblings every tick, which would otherwise replay entry 0.
class Persistent : public Scripted {
 public:
  using Scripted::Scripted;
  void halt() override {
    ++halts;
    // Deliberately skips Scripted::halt() (which rewinds the script); only the
    // status reset is wanted here.
    ActionNode::halt();  // NOLINT(bugprone-parent-virtual-call)
  }
};
}  // namespace

TEST(ReactiveSequence, HaltsRunningChildThatIsNoLongerSelected) {
  Bag b;
  auto* rs = b.add<ReactiveSequenceNode>("rs", cfg());
  auto* a = b.add<Persistent>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success, Status::Running};
  c->script = {Status::Running};
  rs->addChild(a);
  rs->addChild(c);
  EXPECT_EQ(rs->executeTick(), Status::Running);  // c running
  EXPECT_EQ(rs->executeTick(), Status::Running);  // a now running: c halted
  EXPECT_EQ(c->halts, 1);
  EXPECT_EQ(c->ticks, 1);
}

TEST(ReactiveFallback, ReevaluatesFromStartEveryTick) {
  Bag b;
  auto* rf = b.add<ReactiveFallbackNode>("rf", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Running, Status::Success};
  rf->addChild(a);
  rf->addChild(c);
  EXPECT_EQ(rf->executeTick(), Status::Running);
  EXPECT_EQ(rf->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 2);  // catches: latching the Running child (Fallback)
}

TEST(ReactiveFallback, HigherPrioritySuccessHaltsRunningLowerChild) {
  Bag b;
  auto* rf = b.add<ReactiveFallbackNode>("rf", cfg());
  auto* a = b.add<Persistent>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Failure, Status::Success};
  c->script = {Status::Running};
  rf->addChild(a);
  rf->addChild(c);
  EXPECT_EQ(rf->executeTick(), Status::Running);  // c running
  EXPECT_EQ(rf->executeTick(), Status::Success);  // a succeeds first
  EXPECT_EQ(c->halts, 1);  // catches: returning Success without halting c
  EXPECT_EQ(c->ticks, 1);  // catches: ticking c before/after a decided
}

TEST(ReactiveFallback, HigherPriorityRunningHaltsRunningLowerChild) {
  Bag b;
  auto* rf = b.add<ReactiveFallbackNode>("rf", cfg());
  auto* a = b.add<Persistent>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Failure, Status::Running};
  c->script = {Status::Running};
  rf->addChild(a);
  rf->addChild(c);
  EXPECT_EQ(rf->executeTick(), Status::Running);  // c running
  EXPECT_EQ(rf->executeTick(), Status::Running);  // a now running: c halted
  EXPECT_EQ(c->halts, 1);  // catches: not halting children other than Running
  EXPECT_EQ(c->ticks, 1);
}

TEST(ReactiveFallback, AllChildrenFailReturnsFailure) {
  Bag b;
  auto* rf = b.add<ReactiveFallbackNode>("rf", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Failure};
  rf->addChild(a);
  rf->addChild(c);
  EXPECT_EQ(rf->executeTick(), Status::Failure);  // catches: Running/Success
  EXPECT_EQ(c->ticks, 1);  // catches: stopping at the first Failure
}

TEST(ReactiveFallback, SuccessIsImmediateLaterChildNotTicked) {
  Bag b;
  auto* rf = b.add<ReactiveFallbackNode>("rf", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Success};
  c->script = {Status::Failure};
  rf->addChild(a);
  rf->addChild(c);
  EXPECT_EQ(rf->executeTick(), Status::Success);
  EXPECT_EQ(c->ticks, 0);  // catches: ticking every child before deciding
}

TEST(Parallel, SuccessCountReachedSucceedsAndHaltsRunningChild) {
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfgPorts({{"success_count", "2"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Running, Status::Success};
  c->script = {Status::Success};
  d->script = {Status::Running};
  par->addChild(a);
  par->addChild(c);
  par->addChild(d);
  EXPECT_EQ(par->executeTick(), Status::Running);  // 1 of 2 so far
  EXPECT_EQ(par->executeTick(), Status::Success);  // 2 of 2 reached
  EXPECT_EQ(d->halts, 1);  // catches: waiting for all / not halting d
}

TEST(Parallel, FailureCountAboveOneToleratesFewerFailures) {
  Bag b;
  auto* par = b.add<ParallelNode>(
      "par", cfgPorts({{"success_count", "1"}, {"failure_count", "2"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Running, Status::Failure};
  d->script = {Status::Running};
  par->addChild(a);
  par->addChild(c);
  par->addChild(d);
  EXPECT_EQ(par->executeTick(), Status::Running);  // 1 failure < 2
  EXPECT_EQ(par->executeTick(), Status::Failure);  // 2 failures >= 2
  EXPECT_EQ(d->halts, 1);  // catches: failure_count ignored (default 1)
}

TEST(Parallel, UnreachableSuccessThresholdFailsImmediately) {
  // success_count 3 (all) with failure_count 3: a single failure makes the
  // success threshold unreachable, so the node fails without waiting for the
  // failure threshold.
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfgPorts({{"failure_count", "3"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Running, Status::Failure};
  c->script = {Status::Running};
  d->script = {Status::Running};
  par->addChild(a);
  par->addChild(c);
  par->addChild(d);
  EXPECT_EQ(par->executeTick(), Status::Running);
  EXPECT_EQ(par->executeTick(), Status::Failure);  // catches: waiting for 3
  EXPECT_EQ(c->halts, 1);
  EXPECT_EQ(d->halts, 1);
}

TEST(Parallel, ReturnsRunningWhileUndecided) {
  // One success, one failure, one running: neither threshold (2/2) is met and
  // success is still reachable, so the node stays Running.
  Bag b;
  auto* par = b.add<ParallelNode>(
      "par", cfgPorts({{"success_count", "2"}, {"failure_count", "2"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Success};
  c->script = {Status::Failure};
  d->script = {Status::Running};
  par->addChild(a);
  par->addChild(c);
  par->addChild(d);
  EXPECT_EQ(par->executeTick(), Status::Running);  // catches: early verdict
  EXPECT_EQ(d->ticks, 1);
}

TEST(Parallel, HaltMidRoundHaltsRunningChildren) {
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Running};
  c->script = {Status::Running};
  par->addChild(a);
  par->addChild(c);
  EXPECT_EQ(par->executeTick(), Status::Running);
  par->halt();
  EXPECT_EQ(a->halts, 1);  // catches: halt() resetting only the node itself
  EXPECT_EQ(c->halts, 1);
  EXPECT_EQ(par->status(), Status::Idle);
}

TEST(Parallel, NegativeSuccessCountIsRelativeToChildCount) {
  // success_count -2 with 3 children = 2: the verdict comes at the second
  // success (after c, d were ticked), not at the first (1) nor never (3).
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfgPorts({{"success_count", "-2"}}));
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Success};
  c->script = {Status::Running};
  d->script = {Status::Success};
  par->addChild(a);
  par->addChild(c);
  par->addChild(d);
  EXPECT_EQ(par->executeTick(), Status::Success);  // catches: -2 read as all
  EXPECT_EQ(d->ticks, 1);                          // catches: -2 read as 1
}

TEST(ParallelAll, UnresolvedRefFailureCountReadsAsDefault) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"failure_count", "{missing}"}};
  auto* pa = b.add<ParallelAllNode>("pa", c);
  auto* a = b.add<Scripted>("a", cfg());
  auto* d = b.add<Scripted>("d", cfg());
  a->script = {Status::Failure};
  d->script = {Status::Success};
  pa->addChild(a);
  pa->addChild(d);
  EXPECT_EQ(pa->executeTick(), Status::Failure);  // catches: unresolved -> all
}

TEST(ParallelAll, SingleChildRelaysSuccess) {
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  pa->addChild(a);
  EXPECT_EQ(pa->executeTick(), Status::Success);  // catches: threshold 0
}

TEST(IfThenElse, ThenBranchFailurePropagates) {
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Success};
  then_b->script = {Status::Failure};
  else_b->script = {Status::Success};
  ite->addChild(cond);
  ite->addChild(then_b);
  ite->addChild(else_b);
  EXPECT_EQ(ite->executeTick(), Status::Failure);  // catches: then -> Success
  EXPECT_EQ(else_b->ticks, 0);  // catches: falling through to else
}

TEST(IfThenElse, HaltWhileConditionRunningResetsCondition) {
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  cond->script = {Status::Running};
  then_b->script = {Status::Success};
  ite->addChild(cond);
  ite->addChild(then_b);
  EXPECT_EQ(ite->executeTick(), Status::Running);  // condition running
  ite->halt();
  EXPECT_EQ(cond->halts, 1);  // catches: halting only a latched branch
  EXPECT_EQ(ite->status(), Status::Idle);
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(cond->ticks, 2);
}

TEST(WhileDoElse, HaltWhileConditionRunningResetsCondition) {
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  cond->script = {Status::Running};
  do_b->script = {Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);  // condition running
  wde->halt();
  EXPECT_EQ(cond->halts, 1);  // catches: halting only the branches
  EXPECT_EQ(wde->status(), Status::Idle);
  EXPECT_EQ(do_b->halts, 0);
}

TEST(WhileDoElse, ElseBranchFailurePropagates) {
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Failure};
  do_b->script = {Status::Success};
  else_b->script = {Status::Failure};
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Failure);  // catches: else -> Success
  EXPECT_EQ(do_b->ticks, 0);
  EXPECT_EQ(else_b->halts, 1);  // terminal -> children reset to Idle
}

TEST(Switch, UnresolvedVariableSelectsDefault) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"variable", "{v}"}, {"case_1", "a"}};
  auto* sw = b.add<SwitchNode>("sw", c);
  auto* ca = b.add<Scripted>("ca", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  ca->script = {Status::Failure};
  def->script = {Status::Success};
  sw->addChild(ca);
  sw->addChild(def);
  EXPECT_EQ(sw->executeTick(), Status::Success);  // "v" never set -> default
  EXPECT_EQ(ca->ticks, 0);  // catches: unresolved read as "" or as case 1
  EXPECT_EQ(def->ticks, 1);
}

TEST(Switch, AbsentCasePortNeverMatches) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"variable", "{v}"}, {"case_2", "a"}};  // case_1 absent
  auto* sw = b.add<SwitchNode>("sw", c);
  auto* ca = b.add<Scripted>("ca", cfg());
  auto* cb = b.add<Scripted>("cb", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  ca->script = {Status::Failure};
  cb->script = {Status::Success};
  def->script = {Status::Failure};
  sw->addChild(ca);
  sw->addChild(cb);
  sw->addChild(def);
  EXPECT_TRUE(bb->set<std::string>("v", "a"));
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(ca->ticks, 0);  // catches: an absent case_i treated as a wildcard
  EXPECT_EQ(cb->ticks, 1);
}

TEST(Switch, FirstMatchingCaseWins) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"variable", "{v}"}, {"case_1", "a"}, {"case_2", "a"}};
  auto* sw = b.add<SwitchNode>("sw", c);
  auto* ca = b.add<Scripted>("ca", cfg());
  auto* cb = b.add<Scripted>("cb", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  ca->script = {Status::Success};
  cb->script = {Status::Failure};
  def->script = {Status::Failure};
  sw->addChild(ca);
  sw->addChild(cb);
  sw->addChild(def);
  EXPECT_TRUE(bb->set<std::string>("v", "a"));
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(ca->ticks, 1);  // catches: last match wins
  EXPECT_EQ(cb->ticks, 0);
}

TEST(Switch, LiteralVariableMatchesCase) {
  Bag b;
  auto* sw = b.add<SwitchNode>(
      "sw", cfgPorts({{"variable", "b"}, {"case_1", "a"}, {"case_2", "b"}}));
  auto* ca = b.add<Scripted>("ca", cfg());
  auto* cb = b.add<Scripted>("cb", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  ca->script = {Status::Failure};
  cb->script = {Status::Success};
  def->script = {Status::Failure};
  sw->addChild(ca);
  sw->addChild(cb);
  sw->addChild(def);
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(cb->ticks, 1);  // catches: requiring a {ref} variable
  EXPECT_EQ(def->ticks, 0);
}

TEST(Switch, HaltWithNothingRunningHaltsNoChild) {
  Bag b;
  auto* sw =
      b.add<SwitchNode>("sw", cfgPorts({{"variable", "a"}, {"case_1", "a"}}));
  auto* ca = b.add<Scripted>("ca", cfg());
  auto* def = b.add<Scripted>("def", cfg());
  ca->script = {Status::Success};
  def->script = {Status::Success};
  sw->addChild(ca);
  sw->addChild(def);
  sw->halt();               // Idle: nothing to halt
  EXPECT_EQ(ca->halts, 0);  // catches: halting every child unconditionally
  EXPECT_EQ(def->halts, 0);
  EXPECT_EQ(sw->status(), Status::Idle);
}

TEST(TryCatch, HaltWhenIdleOrTerminalHaltsNoChild) {
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Success};
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(catch_c);
  tc->halt();                  // Idle
  EXPECT_EQ(try_a->halts, 0);  // catches: halting every child unconditionally
  EXPECT_EQ(catch_c->halts, 0);
  EXPECT_EQ(tc->executeTick(), Status::Success);
  const int after_verdict = try_a->halts;
  tc->halt();  // terminal: children already reset to Idle
  EXPECT_EQ(try_a->halts, after_verdict);
  EXPECT_EQ(catch_c->halts, 0);
  EXPECT_EQ(tc->status(), Status::Idle);
}

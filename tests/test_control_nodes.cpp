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
  EXPECT_EQ(seq->executeTick(), Status::Running);  // a running, c not ticked
  EXPECT_EQ(c->ticks, 0);
  EXPECT_EQ(seq->executeTick(), Status::Success);  // a success, then c success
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
  seq->executeTick();  // failure, resets
  seq->executeTick();  // ticks 'a' again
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
  seq->executeTick();  // a success, c failure -> keep memory
  seq->executeTick();  // resumes at c, does not re-tick a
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
  EXPECT_EQ(a->ticks, 2);  // re-evaluated from the start each tick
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
  EXPECT_EQ(par->executeTick(), Status::Success);  // default: all must succeed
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
  EXPECT_EQ(par->executeTick(), Status::Failure);  // one failure, threshold 1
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
  // A fails on tick 1 while C is still Running: the node must stay Running (no
  // early-failure short-circuit) and must NOT halt the failed child; the
  // verdict comes only once C also finishes.
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->script = {Status::Failure};
  c->script = {Status::Running, Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(),
            Status::Running);  // A failed but C still running
  EXPECT_EQ(a->halts, 0);      // failed child is not halted early
  EXPECT_EQ(a->ticks, 1);
  EXPECT_EQ(pa->executeTick(),
            Status::Failure);  // C done -> verdict (A failed)
  EXPECT_EQ(a->ticks, 1);      // completed child is not re-ticked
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

// failure_count=-1 resolves to "all children must fail": two of three failing
// is not enough, three of three is.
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

// failure_count=0 clamps up to 1. The discriminating case is "no failures":
// an unclamped threshold of 0 would fail the node (0 >= 0) even then.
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

// failure_count=5 with 3 children clamps down to 3. The discriminating case is
// "all fail": an unclamped threshold of 5 could never be reached (3 >= 5 is
// false), so the node would succeed even though every child failed.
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
  EXPECT_EQ(pa->executeTick(), Status::Failure);  // default 1 -> any failure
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
  EXPECT_EQ(a->ticks, 2);  // re-run on the second entry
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
  EXPECT_EQ(a->ticks, 2);  // re-ticked from Idle after halt
}

TEST(ParallelAll, SingleChildRelaysResult) {
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  pa->addChild(a);
  EXPECT_EQ(pa->executeTick(),
            Status::Failure);  // 1 child, threshold clamps to 1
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
  // A failing round followed by a passing round: the verdict must reflect THIS
  // round's failures, not stale counts/state from the previous round.
  Bag b;
  auto* pa = b.add<ParallelAllNode>("pa", cfg());
  auto* a = b.add<FailsThenSucceeds>("a", cfg());
  auto* c = b.add<Scripted>("c", cfg());
  a->threshold = 1;  // fails on round 1, then succeeds on round 2
  c->script = {Status::Success};
  pa->addChild(a);
  pa->addChild(c);
  EXPECT_EQ(pa->executeTick(), Status::Failure);  // round 1: a fails
  EXPECT_EQ(pa->executeTick(),
            Status::Success);  // round 2: a succeeds, recount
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
// per-round completion record must not be derived from the child's status():
// each new round still ticks it exactly once.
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
  EXPECT_EQ(par->executeTick(), Status::Success);  // round 1
  EXPECT_EQ(par->executeTick(), Status::Success);  // round 2: replayed result
  EXPECT_EQ(hook.calls, 2);
  EXPECT_EQ(leaf->ticks, 1);  // RunOnce did not re-run its own child
}

// A finished child is remembered within a round: it is read back, not
// re-ticked, while a sibling is still Running.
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

// halt() mid-round must forget which children finished: the halted (now Idle)
// child is ticked again in the next round instead of being read back.
TEST(Parallel, HaltMidRoundForgetsFinishedChildren) {
  Bag b;
  auto* par = b.add<ParallelNode>("par", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  auto* r = b.add<Scripted>("r", cfg());
  a->script = {Status::Success};
  r->script = {Status::Running};
  par->addChild(a);
  par->addChild(r);
  EXPECT_EQ(par->executeTick(), Status::Running);  // a finished, r running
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
  EXPECT_EQ(pa->executeTick(), Status::Running);  // a finished, r running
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
  EXPECT_EQ(pa->executeTick(), Status::Failure);  // round 1
  EXPECT_EQ(pa->executeTick(), Status::Failure);  // round 2: replayed result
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
  EXPECT_EQ(else_b->ticks, 0);  // else not taken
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
  EXPECT_EQ(ite->executeTick(), Status::Success);  // from else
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
  EXPECT_EQ(ite->executeTick(), Status::Running);  // cond once, then running
  EXPECT_EQ(ite->executeTick(), Status::Success);  // then completes
  EXPECT_EQ(cond->ticks, 1);  // condition not re-ticked while latched
  // After completion the condition is re-evaluated on the next run.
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
  EXPECT_EQ(ite->executeTick(), Status::Running);  // condition still deciding
  EXPECT_EQ(then_b->ticks, 0);
  EXPECT_EQ(ite->executeTick(), Status::Success);  // condition success -> then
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
  EXPECT_EQ(ite->executeTick(), Status::Running);  // then latched + running
  ite->halt();
  EXPECT_EQ(then_b->halts, 1);
  EXPECT_EQ(ite->status(), Status::Idle);
  // After halt the condition is evaluated again from the start.
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(cond->ticks, 2);
}

TEST(IfThenElse, ResetsStatefulConditionToIdle) {
  // Child 0 is a StatefulActionNode (RunOnce: onStart -> Running, onRunning ->
  // Success). After a full run the condition must be reset so the next run
  // re-enters onStart rather than returning a stale terminal status.
  Bag b;
  auto* ite = b.add<IfThenElseNode>("ite", cfg());
  auto* cond = b.add<RunOnce>("cond", cfg());
  auto* then_b = b.add<Scripted>("then", cfg());
  then_b->script = {Status::Success};
  ite->addChild(cond);
  ite->addChild(then_b);
  EXPECT_EQ(ite->executeTick(), Status::Running);  // cond onStart -> Running
  EXPECT_EQ(ite->executeTick(), Status::Success);  // cond Success -> then
  EXPECT_EQ(cond->started, 1);
  // Second run: the condition must start over from Idle.
  EXPECT_EQ(ite->executeTick(), Status::Running);
  EXPECT_EQ(cond->started, 2);  // onStart re-entered (not a stale Success)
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
  EXPECT_EQ(ite->executeTick(), Status::Running);  // else latched + running
  EXPECT_EQ(ite->executeTick(), Status::Success);  // else completes
  EXPECT_EQ(cond->ticks, 1);  // condition not re-ticked while else latched
  EXPECT_EQ(then_b->ticks, 0);
}

// A child that retains its terminal result (here a StatefulActionNode, which
// keeps Success until halted) must be reset when Switch returns a terminal
// status, so re-selecting it runs onStart() again. Catches: Switch leaving the
// selected child's terminal status in place, which made such a child replay its
// old result on every re-selection without re-running (BT.CPP resets here too).
TEST(Switch, TerminalResultResetsSelectedChildSoItRerunsOnReselection) {
  auto bb = Blackboard::create();
  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"variable", "{v}"}, {"case_1", "a"}};
  auto* sw = b.add<SwitchNode>("sw", c);
  auto* ca =
      b.add<RunOnce>("ca", cfg());  // StatefulActionNode: retains Success
  auto* def = b.add<Scripted>("def", cfg());
  def->script = {Status::Success};
  sw->addChild(ca);
  sw->addChild(def);
  EXPECT_TRUE(bb->set<std::string>("v", "a"));
  // Run 1: onStart -> Running, then onRunning -> Success.
  EXPECT_EQ(sw->executeTick(), Status::Running);
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(ca->status(), Status::Idle);  // reset on the terminal result
  // Run 2: re-selected, so onStart runs again instead of replaying Success.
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
  EXPECT_EQ(sw->executeTick(), Status::Success);  // re-reads, re-selects case 1
  EXPECT_EQ(ca->ticks, 2);                        // ticked again after terminal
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
  EXPECT_EQ(sw->executeTick(), Status::Running);  // ca running
  EXPECT_EQ(ca->halts, 0);
  EXPECT_TRUE(bb->set<std::string>("v", "b"));  // selection changes
  EXPECT_EQ(sw->executeTick(), Status::Success);
  EXPECT_EQ(ca->halts, 1);  // previously-running ca was halted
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
  EXPECT_EQ(else_b->ticks, 0);  // else not taken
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
  EXPECT_EQ(wde->executeTick(), Status::Success);  // from else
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
  // The reactive difference from IfThenElse: the condition is re-ticked every
  // tick (not latched) while the `do` branch keeps running.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  cond->script = {Status::Success};  // stays Success
  do_b->script = {Status::Running, Status::Running, Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(wde->executeTick(), Status::Success);
  EXPECT_EQ(cond->ticks, 3);  // re-evaluated every tick, not latched
  EXPECT_EQ(do_b->ticks, 3);
}

TEST(WhileDoElse, ConditionFlipHaltsRunningDoAndRunsElse) {
  // 3-child form: a running `do` is halted when the condition flips to Failure,
  // and the `else` branch runs the same tick.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Success, Status::Failure};
  do_b->script = {Status::Running};  // keeps running
  else_b->script = {Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);  // do running
  EXPECT_EQ(do_b->halts, 0);
  EXPECT_EQ(wde->executeTick(), Status::Success);  // condition flips -> else
  EXPECT_EQ(do_b->halts, 1);  // running do halted on the flip
  EXPECT_EQ(else_b->ticks, 1);
}

TEST(WhileDoElse, TwoChildConditionFlipHaltsRunningDo) {
  // 2-child form: when the condition flips to Failure there is no else, so a
  // running `do` is halted and the node returns Failure.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  cond->script = {Status::Success, Status::Failure};
  do_b->script = {Status::Running};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);  // do running
  EXPECT_EQ(wde->executeTick(), Status::Failure);  // flip -> no else -> Failure
  EXPECT_EQ(do_b->halts, 1);  // running do halted on the flip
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
  EXPECT_EQ(wde->executeTick(), Status::Running);  // condition still deciding
  EXPECT_EQ(do_b->ticks, 0);                       // no branch ticked yet
  EXPECT_EQ(wde->executeTick(), Status::Success);  // condition Success -> do
  EXPECT_EQ(do_b->ticks, 1);
}

TEST(WhileDoElse, ResetsStatefulConditionToIdleAfterTerminal) {
  // After a terminal branch result the condition (a StatefulActionNode) is
  // reset to Idle, so the next run re-enters onStart rather than a stale
  // status.
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<RunOnce>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  do_b->script = {Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);  // cond onStart -> Running
  EXPECT_EQ(wde->executeTick(), Status::Success);  // cond Success -> do Success
  EXPECT_EQ(cond->started, 1);
  // Second run: the condition must start over from Idle.
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(cond->started, 2);  // onStart re-entered (not a stale Success)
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
  EXPECT_EQ(wde->executeTick(), Status::Running);  // do running
  wde->halt();
  EXPECT_EQ(do_b->halts, 1);
  EXPECT_EQ(wde->status(), Status::Idle);
  // After halt the condition is evaluated again from the start.
  EXPECT_EQ(wde->executeTick(), Status::Running);
  EXPECT_EQ(cond->ticks, 2);
}

TEST(WhileDoElse, ConditionFlipHaltsRunningElseAndRunsDo) {
  // Mirror of the do-halt case: a running `else` is halted when the condition
  // flips back to Success, and the `do` branch runs the same tick (exercises
  // the haltChild(other) arm with other == 2).
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Failure, Status::Success};
  do_b->script = {Status::Success};
  else_b->script = {Status::Running};  // keeps running
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);  // else running
  EXPECT_EQ(else_b->halts, 0);
  EXPECT_EQ(wde->executeTick(), Status::Success);  // condition flips -> do
  EXPECT_EQ(else_b->halts, 1);  // running else halted on the flip
  EXPECT_EQ(do_b->ticks, 1);
}

TEST(WhileDoElse, PropagatesDoFailureAndResets) {
  // A `do` branch that returns Failure propagates as the node's Failure (not
  // swallowed into Success) and still resets all children to Idle.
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
  EXPECT_EQ(wde->executeTick(), Status::Failure);  // do's Failure propagates
  EXPECT_EQ(else_b->ticks, 0);                     // else not taken
  EXPECT_EQ(do_b->halts, 1);  // terminal -> all children reset to Idle
}

TEST(WhileDoElse, ElseRunsAcrossTicksReEvaluatingCondition) {
  // The else-side mirror of ReEvaluatesConditionEveryTick: while `else` runs
  // across ticks, the condition is still re-ticked every tick (not latched).
  Bag b;
  auto* wde = b.add<WhileDoElseNode>("wde", cfg());
  auto* cond = b.add<Scripted>("cond", cfg());
  auto* do_b = b.add<Scripted>("do", cfg());
  auto* else_b = b.add<Scripted>("else", cfg());
  cond->script = {Status::Failure};  // stays Failure
  do_b->script = {Status::Success};
  else_b->script = {Status::Running, Status::Success};
  wde->addChild(cond);
  wde->addChild(do_b);
  wde->addChild(else_b);
  EXPECT_EQ(wde->executeTick(), Status::Running);  // else running
  EXPECT_EQ(wde->executeTick(), Status::Success);  // else completes
  EXPECT_EQ(cond->ticks, 2);  // re-evaluated every tick, not latched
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
  EXPECT_EQ(try_b->ticks, 1);  // the whole try body ran, not just child 0
  EXPECT_EQ(catch_c->ticks,
            0);  // catch never ticked when the try body succeeds
}

TEST(TryCatch, TryFailureRunsCatchSameTick) {
  // A synchronous try failure routes to the catch IN THE SAME TICK: one
  // executeTick returns Failure, not Running-then-Failure.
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
  EXPECT_EQ(catch_c->ticks, 1);  // catch ran in the same tick
  // The catch returned Success, yet the node reports Failure: the catch's own
  // result never makes the node succeed.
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
  EXPECT_EQ(tc->executeTick(), Status::Running);  // catch running
  EXPECT_EQ(tc->executeTick(), Status::Failure);  // catch done -> Failure
  EXPECT_EQ(try_a->ticks, 1);  // failed try child not re-ticked during catch
}

TEST(TryCatch, RunningTryChildThenFailureRoutesToCatch) {
  // A try child that was Running and then fails is that first failure and does
  // not advance; it routes to the catch.
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<Scripted>("try_a", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->script = {Status::Running, Status::Failure};
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Running);  // try child running
  EXPECT_EQ(catch_c->ticks, 0);                   // catch not yet ticked
  EXPECT_EQ(tc->executeTick(),
            Status::Failure);  // try fails -> catch -> Failure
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
  EXPECT_EQ(try_b->ticks, 0);  // a later try child is never ticked
  EXPECT_EQ(catch_c->ticks, 1);
}

TEST(TryCatch, AdvancesThroughTrySuccessThenCatchOnLaterFailure) {
  // try_a succeeds and the body advances to try_b, which fails -> catch runs.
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
  // Round 1 fails through the catch; round 2 the try body succeeds, so the
  // catch is not ticked again (latch cleared, restart at the try body).
  Bag b;
  auto* tc = b.add<TryCatchNode>("tc", cfg());
  auto* try_a = b.add<FailsThenSucceeds>("try_a", cfg());
  auto* catch_c = b.add<Scripted>("catch", cfg());
  try_a->threshold = 1;  // fails round 1, then succeeds round 2
  catch_c->script = {Status::Success};
  tc->addChild(try_a);
  tc->addChild(catch_c);
  EXPECT_EQ(tc->executeTick(), Status::Failure);  // round 1: try fails -> catch
  EXPECT_EQ(tc->executeTick(), Status::Success);  // round 2: try succeeds
  EXPECT_EQ(catch_c->ticks, 1);                   // catch ran only in round 1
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
  EXPECT_EQ(try_a->ticks, 2);    // re-ticked from the start after halt
  EXPECT_EQ(catch_c->ticks, 0);  // the catch was never involved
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
  EXPECT_EQ(tc->executeTick(),
            Status::Running);  // in catch phase, catch running
  tc->halt();
  EXPECT_EQ(catch_c->halts, 1);
  EXPECT_EQ(tc->status(), Status::Idle);
  tc->executeTick();           // restarts at the try body (latch cleared)
  EXPECT_EQ(try_a->ticks, 2);  // try child ticked again (not jumped into catch)
  EXPECT_EQ(catch_c->ticks, 2);  // then the catch re-ran this round
}

TEST(TryCatch, RemembersTryPositionAcrossTicks) {
  // An earlier try child succeeds, then a later try child is Running across
  // ticks: the earlier child is not re-ticked (current_ is remembered).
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
  EXPECT_EQ(tc->executeTick(), Status::Running);  // try_a ok, try_b running
  EXPECT_EQ(tc->executeTick(), Status::Success);  // try_b completes
  EXPECT_EQ(try_a->ticks, 1);  // earlier try child not re-ticked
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
  EXPECT_EQ(c->halts, 1);  // catches: leaving a de-selected child Running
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

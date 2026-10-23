#include <gtest/gtest.h>

#include "test_helpers.h"

TEST(Sequence, Success) {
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

TEST(Sequence, Failure) {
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

TEST(Sequence, Running) {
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

TEST(Parallel, FailureThreshold) {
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

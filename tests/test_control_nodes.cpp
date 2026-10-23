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

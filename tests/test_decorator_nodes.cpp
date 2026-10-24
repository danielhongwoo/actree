#include <gtest/gtest.h>

#include <chrono>
#include <thread>

#include "test_helpers.h"

TEST(Decorator, Inverter) {
  Bag b;
  auto* inv = b.add<InverterNode>("inv", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Success};
  inv->setChild(a);
  EXPECT_EQ(inv->executeTick(), Status::Failure);
}

TEST(Decorator, ForceSuccess) {
  Bag b;
  auto* fs = b.add<ForceSuccessNode>("fs", cfg());
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Failure};
  fs->setChild(a);
  EXPECT_EQ(fs->executeTick(), Status::Success);
}

TEST(Decorator, Repeat) {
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
}

// A large delay is always still waiting within a test's run time, so these
// assertions are deterministic (the wait check compares against a deadline many
// seconds in the future). Only DelayElapses below sleeps past a short delay.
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

// A non-integer value also reads as the default (0), unlike TimeoutNode which
// keeps its last member value on an unresolved port.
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
  EXPECT_EQ(delay->status(), Status::Running);       // recorded status is Running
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
  EXPECT_EQ(a->halts, 0);  // waiting -> child never ticked, so halt() does not halt it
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

// After a short delay elapses the child is ticked every tick (the delay is not
// re-applied while it runs); on a terminal status the node re-waits on the next
// entry. sleep_for never returns early, so passing the deadline is guaranteed.
TEST(Decorator, DelayElapsesThenTicksChildWithoutReapplying) {
  Bag b;
  auto* delay = b.add<DelayNode>("delay", cfgPorts({{"delay_msec", "10"}}));
  auto* a = b.add<Scripted>("a", cfg());
  a->script = {Status::Running, Status::Running, Status::Success};
  delay->setChild(a);

  EXPECT_EQ(delay->executeTick(), Status::Running);  // entry: waiting
  EXPECT_EQ(a->ticks, 0);

  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  // Elapsed: the child is ticked every tick while it stays Running; the delay
  // is not re-applied (ticks advance 1 -> 2 -> 3 on consecutive ticks).
  EXPECT_EQ(delay->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 1);
  EXPECT_EQ(delay->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 2);
  EXPECT_EQ(delay->executeTick(), Status::Success);
  EXPECT_EQ(a->ticks, 3);

  // Terminal result returned the node to Idle: the next tick waits again.
  EXPECT_EQ(delay->executeTick(), Status::Running);
  EXPECT_EQ(a->ticks, 3);
}

#include <gtest/gtest.h>

#include <chrono>
#include <thread>

#include "test_helpers.h"

TEST(StatefulAction, Transitions) {
  Bag b;
  auto* node = b.add<RunOnce>("run", cfg());
  EXPECT_EQ(node->status(), Status::Idle);
  EXPECT_EQ(node->executeTick(), Status::Running);  // onStart
  EXPECT_EQ(node->started, 1);
  EXPECT_EQ(node->executeTick(), Status::Success);  // onRunning
  EXPECT_EQ(node->ran, 1);
}

TEST(StatefulAction, HaltTriggersOnHalted) {
  Bag b;
  auto* node = b.add<RunOnce>("run", cfg());
  node->executeTick();  // Running
  node->halt();
  EXPECT_EQ(node->halted, 1);
  EXPECT_EQ(node->status(), Status::Idle);
}

//--------------------------------------------------------------------
// ThreadedActionNode: work() runs on a worker thread, polled via ticks.
class SleepyThreaded : public ThreadedActionNode {
 public:
  using ThreadedActionNode::ThreadedActionNode;

 protected:
  Status work() override {
    for (int i = 0; i < 100 && !isHaltRequested(); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return isHaltRequested() ? Status::Failure : Status::Success;
  }
};

TEST(ThreadedAction, RunsToSuccess) {
  NodeConfig cfg;
  SleepyThreaded node("sleepy", cfg);
  EXPECT_EQ(node.executeTick(), Status::Running);  // launches the worker
  while (node.executeTick() == Status::Running) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  EXPECT_EQ(node.status(), Status::Success);
}

TEST(ThreadedAction, HaltCancelsAndJoins) {
  NodeConfig cfg;
  SleepyThreaded node("sleepy", cfg);
  EXPECT_EQ(node.executeTick(), Status::Running);
  node.halt();  // cooperative cancel + join
  EXPECT_EQ(node.status(), Status::Idle);
}

//--------------------------------------------------------------------
// Subtrees and scope.

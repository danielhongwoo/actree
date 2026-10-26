#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "test_helpers.h"

TEST(StatefulAction, OnStartThenOnRunningToSuccess) {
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
  std::atomic<int> iterations{0};
  std::atomic<bool> work_returned{false};

 protected:
  Status work() override {
    for (int i = 0; i < 100 && !isHaltRequested(); ++i) {
      ++iterations;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    work_returned = true;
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

// halt() signals cancellation (the worker stops polling well before its 100
// iterations) and joins (work() has returned by the time halt() returns).
TEST(ThreadedAction, HaltCancelsAndJoins) {
  NodeConfig cfg;
  SleepyThreaded node("sleepy", cfg);
  EXPECT_EQ(node.executeTick(), Status::Running);
  node.halt();
  EXPECT_TRUE(node.work_returned);  // joined
  EXPECT_LT(node.iterations, 100);  // cancelled early
  EXPECT_EQ(node.status(), Status::Idle);
}

class ThrowingThreaded : public ThreadedActionNode {
 public:
  using ThreadedActionNode::ThreadedActionNode;

 protected:
  Status work() override { throw std::runtime_error("boom"); }
};

class CountingThreaded : public ThreadedActionNode {
 public:
  using ThreadedActionNode::ThreadedActionNode;
  std::atomic<int> runs{0};

 protected:
  Status work() override {
    ++runs;
    return isHaltRequested() ? Status::Failure : Status::Success;
  }
};

// Records the hook order and the thread each hook ran on.
class LoggingThreaded : public ThreadedActionNode {
 public:
  using ThreadedActionNode::ThreadedActionNode;
  std::vector<std::string> log;  // tick-thread writes + worker write
  std::thread::id tick_thread;
  std::thread::id work_thread;
  Status completed_with = Status::Idle;

 protected:
  void onStart() override {
    tick_thread = std::this_thread::get_id();
    log.push_back("start");
  }
  Status work() override {
    work_thread = std::this_thread::get_id();
    log.push_back("work");  // ordered before get() by the future
    return Status::Failure;
  }
  void onComplete(Status result) override {
    completed_with = result;
    log.push_back("complete");
  }
};

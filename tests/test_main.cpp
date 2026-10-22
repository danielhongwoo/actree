#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <ostream>
#include <string>
#include <thread>
#include <vector>

#include "actree/actree.h"

using namespace actree;

// Pretty-print Status in assertion failures.
namespace actree {
inline void PrintTo(const Status& s, std::ostream* os) { *os << toString(s); }
}  // namespace actree

namespace {
//--------------------------------------------------------------------
// Helpers: owns nodes so raw pointers stay valid during a test.
struct Bag {
  std::vector<std::unique_ptr<TreeNode>> nodes;

  template <typename T, typename... Args>
  T* add(Args&&... args) {
    auto ptr = std::make_unique<T>(std::forward<Args>(args)...);
    T* raw = ptr.get();
    nodes.push_back(std::move(ptr));
    return raw;
  }
};

NodeConfig cfg() { return NodeConfig{}; }

NodeConfig cfgPorts(PortsRemapping ports) {
  NodeConfig c;
  c.ports = std::move(ports);
  return c;
}

// Returns a scripted sequence of statuses; repeats the last one. Resets on
// halt.
class Scripted : public ActionNode {
 public:
  Scripted(const std::string& n, const NodeConfig& c) : ActionNode(n, c) {}
  std::vector<Status> script;
  size_t idx = 0;
  int ticks = 0;
  int halts = 0;

  Status tick() override {
    ++ticks;
    Status s = script.empty()
                   ? Status::Success
                   : script[idx < script.size() ? idx : script.size() - 1];
    ++idx;
    return s;
  }
  void halt() override {
    ++halts;
    idx = 0;
    ActionNode::halt();
  }
};

// Fails `threshold` times (persistently, across halts), then succeeds.
class FailsThenSucceeds : public ActionNode {
 public:
  FailsThenSucceeds(const std::string& n, const NodeConfig& c)
      : ActionNode(n, c) {}
  int threshold = 0;
  int calls = 0;
  Status tick() override {
    ++calls;
    return (calls > threshold) ? Status::Success : Status::Failure;
  }
};

class RunOnce : public StatefulActionNode {
 public:
  RunOnce(const std::string& n, const NodeConfig& c)
      : StatefulActionNode(n, c) {}
  int started = 0, ran = 0, halted = 0;
  Status onStart() override {
    ++started;
    return Status::Running;
  }
  Status onRunning() override {
    ++ran;
    return Status::Success;
  }
  void onHalted() override { ++halted; }
};

}  // namespace

//--------------------------------------------------------------------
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

TEST(Blackboard, Ports) {
  auto bb = Blackboard::create();
  bb->set<int>("shared", 42);

  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"in", "{shared}"}, {"lit", "7"}};
  auto* node = b.add<Scripted>("n", c);

  EXPECT_EQ(node->getInput<int>("in").value_or(-1), 42);
  EXPECT_EQ(node->getInput<int>("lit").value_or(-1), 7);
  EXPECT_FALSE(node->getInput<int>("missing").has_value());

  node->setOutput<int>("in", 100);
  EXPECT_EQ(node->getInput<int>("in").value_or(-1), 100);
}

TEST(Factory, JsonTree) {
  const std::string json = R"({
    "root": {
      "type": "Sequence",
      "children": [
        { "type": "always_ok" },
        { "type": "Inverter", "children": [ { "type": "always_fail" } ] }
      ]
    }
  })";

  ActionTreeFactory factory;
  factory.registerSimpleAction("always_ok",
                               [](TreeNode&) { return Status::Success; });
  factory.registerSimpleAction("always_fail",
                               [](TreeNode&) { return Status::Failure; });

  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

TEST(Factory, MalformedJsonReturnsError) {
  ActionTreeFactory factory;
  Result<Tree> built = factory.createTreeFromJson("{ not valid json ");
  EXPECT_FALSE(built.hasValue());
  EXPECT_FALSE(built.error().empty());
}

TEST(Factory, UnknownNodeTypeReturnsError) {
  ActionTreeFactory factory;
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "DoesNotExist" }
  })");
  EXPECT_FALSE(built.hasValue());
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

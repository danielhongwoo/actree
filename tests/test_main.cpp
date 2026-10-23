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
  EXPECT_TRUE(bb->set<int>("shared", 42));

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

//--------------------------------------------------------------------
// Subtrees and scope.

// Registers leaf nodes used by the subtree tests.
namespace {
void registerScopeNodes(ActionTreeFactory& factory) {
  factory.registerSimpleAction("always_ok",
                               [](TreeNode&) { return Status::Success; });
  factory.registerSimpleAction("always_fail",
                               [](TreeNode&) { return Status::Failure; });
  // Writes 42 to its "dst" output port.
  factory.registerSimpleAction("write42", [](TreeNode& n) {
    n.setOutput<int>("dst", 42);
    return Status::Success;
  });
  // Succeeds iff its "src" input port reads 42.
  factory.registerSimpleAction("expect42", [](TreeNode& n) {
    auto v = n.getInput<int>("src");
    return (v && *v == 42) ? Status::Success : Status::Failure;
  });
  factory.registerSimpleAction("forever_running",
                               [](TreeNode&) { return Status::Running; });
  // Succeeds iff its "x" input port has no value.
  factory.registerSimpleAction("expect_absent", [](TreeNode& n) {
    return n.getInput<int>("x").has_value() ? Status::Failure : Status::Success;
  });
}
}  // namespace

TEST(Subtree, RemapIsBidirectional) {
  // write42 runs inside the subtree and writes to the subtree key "inner",
  // which is remapped to the parent key "outer"; expect42 reads "outer" in the
  // parent scope and must see the value that crossed the boundary.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "Sequence", "children": [
        { "type": "SubTree", "id": "Sub", "remap": { "inner": "{outer}" } },
        { "type": "expect42", "ports": { "src": "{outer}" } }
      ] },
      "Sub": { "type": "write42", "ports": { "dst": "{inner}" } }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_TRUE(built.value().blackboard()->contains("outer"));
}

TEST(Subtree, IsolationByDefault) {
  // "secret" is written inside the subtree but is not remapped, so it stays
  // private to the child scope and never appears in the parent blackboard.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub" },
      "Sub": { "type": "write42", "ports": { "dst": "{secret}" } }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_FALSE(built.value().blackboard()->contains("secret"));
}

TEST(Subtree, LiteralBindingIsReadOnly) {
  // "n" is bound to the literal "5": reads convert to 5, writes are rejected.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub", "remap": { "n": "5" } },
      "Sub": { "type": "lit_check", "ports": { "x": "{n}" } }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  factory.registerSimpleAction("lit_check", [](TreeNode& n) {
    auto v = n.getInput<int>("x");
    bool read_ok = v && *v == 5;
    bool write_rejected = !n.setOutput<int>("x", 99);
    return (read_ok && write_rejected) ? Status::Success : Status::Failure;
  });
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

TEST(Subtree, Passthrough) {
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub" },
      "Sub": { "type": "always_fail" }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Failure);
}

TEST(Subtree, UnknownNameIsBuildError) {
  const std::string json = R"({
    "root": "Main",
    "trees": { "Main": { "type": "SubTree", "id": "DoesNotExist" } }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  EXPECT_FALSE(built.hasValue());
}

TEST(Subtree, CycleIsBuildError) {
  const std::string json = R"({
    "root": "A",
    "trees": { "A": { "type": "SubTree", "id": "A" } }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  EXPECT_FALSE(built.hasValue());
}

TEST(Subtree, ExceedingMaxDepthIsBuildError) {
  // Build a chain deeper than the maximum depth (via the in-memory API).
  NodeDef cur;
  cur.type = "always_ok";
  for (int i = 0; i < 1002; ++i) {
    NodeDef inv;
    inv.type = "Inverter";
    inv.children.push_back(std::move(cur));
    cur = std::move(inv);
  }
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromDefinition(cur);
  EXPECT_FALSE(built.hasValue());
}

TEST(Subtree, BoundKeyAbsentReadsAsMissing) {
  // "inner" is bound to the parent key "outer", which is never written; a read
  // resolves to the parent slot and finds no value (nullopt), not an error.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub", "remap": { "inner": "{outer}" } },
      "Sub": { "type": "expect_absent", "ports": { "x": "{inner}" } }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

TEST(Subtree, NestedRemapChain) {
  // write42 is two scopes deep; its value crosses two boundaries (inner -> mid
  // -> top) and must land in the root scope key "top".
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Mid", "remap": { "mid": "{top}" } },
      "Mid": { "type": "SubTree", "id": "Inner", "remap": { "inner": "{mid}" } },
      "Inner": { "type": "write42", "ports": { "dst": "{inner}" } }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  auto v = built.value().blackboard()->get("top");
  ASSERT_TRUE(v.has_value());
  EXPECT_EQ(std::get<int>(*v), 42);
}

TEST(Subtree, HaltResetsRunningBody) {
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub" },
      "Sub": { "type": "forever_running" }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Running);
  built.value().halt();
  EXPECT_EQ(built.value().root()->status(), Status::Idle);
}

TEST(Subtree, RetickAfterTerminalReenters) {
  // The SubTree adds no latch: re-ticking after a terminal result re-runs the
  // body (which governs its own re-entry).
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub" },
      "Sub": { "type": "always_ok" }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

TEST(Subtree, RootNamesUnknownTreeIsError) {
  const std::string json = R"({
    "root": "Missing",
    "trees": { "Main": { "type": "always_ok" } }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  EXPECT_FALSE(factory.createTreeFromJson(json).hasValue());
}

TEST(Subtree, DeclaredChildrenIsError) {
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub",
                "children": [ { "type": "always_ok" } ] },
      "Sub": { "type": "always_ok" }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  EXPECT_FALSE(factory.createTreeFromJson(json).hasValue());
}

TEST(Subtree, InlineRootWithTreesIsError) {
  // When "trees" is present, "root" must be a string naming an entry.
  const std::string json = R"({
    "root": { "type": "always_ok" },
    "trees": { "Main": { "type": "always_ok" } }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  EXPECT_FALSE(factory.createTreeFromJson(json).hasValue());
}

TEST(Subtree, DepthCountsThroughExpansion) {
  // A chain of subtrees, each expanding the next, must count toward the depth
  // limit (expansion increments depth, not just source nesting).
  TreeSet set;
  const int n = 1002;
  for (int i = 0; i < n; ++i) {
    NodeDef sub;
    sub.type = "SubTree";
    sub.subtree_id = "t" + std::to_string(i + 1);
    set.trees["t" + std::to_string(i)] = sub;
  }
  NodeDef leaf;
  leaf.type = "always_ok";
  set.trees["t" + std::to_string(n)] = leaf;
  set.root = set.trees["t0"];

  ActionTreeFactory factory;
  registerScopeNodes(factory);
  EXPECT_FALSE(factory.createTreeFromDefinition(set).hasValue());
}

//--------------------------------------------------------------------
// Observation and instrumentation.

namespace {
struct RecordingObserver : TreeObserver {
  struct Event {
    uint16_t uid;
    Status previous;
    Status next;
    uint64_t tick;
  };
  std::vector<Event> events;
  void onStatusChange(const TreeNode& node, Status previous, Status next,
                      uint64_t tick) noexcept override {
    events.push_back({node.uid(), previous, next, tick});
  }
};

struct ForceStatusHook : PreTickHook {
  Status forced = Status::Success;
  std::optional<Status> onPreTick(const TreeNode&, uint64_t) noexcept override {
    return forced;
  }
};
}  // namespace

TEST(Instrumentation, ObserverSeesChangesIncludingHalt) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("forever_running",
                               [](TreeNode&) { return Status::Running; });
  Result<Tree> built = factory.createTreeFromJson(
      R"({ "root": { "type": "forever_running" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  RecordingObserver obs;
  tree.setObserver(&obs);

  EXPECT_EQ(tree.tickOnce(), Status::Running);  // Idle -> Running (tick 1)
  EXPECT_EQ(tree.tickOnce(), Status::Running);  // unchanged -> no event
  tree.halt();                                  // Running -> Idle

  ASSERT_EQ(obs.events.size(), 2u);
  EXPECT_EQ(obs.events[0].previous, Status::Idle);
  EXPECT_EQ(obs.events[0].next, Status::Running);
  EXPECT_EQ(obs.events[0].tick, 1u);
  EXPECT_EQ(obs.events[1].previous, Status::Running);
  EXPECT_EQ(obs.events[1].next, Status::Idle);
  // halt does not advance the counter; it carries the current index (2 after
  // the two ticks above).
  EXPECT_EQ(obs.events[1].tick, 2u);
}

TEST(Instrumentation, ForcedResultIsAlsoObserved) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  Result<Tree> built =
      factory.createTreeFromJson(R"({ "root": { "type": "ok" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  RecordingObserver obs;
  tree.setObserver(&obs);
  ForceStatusHook hook;
  hook.forced = Status::Failure;
  tree.setPreTickHook(&hook);

  EXPECT_EQ(tree.tickOnce(), Status::Failure);
  ASSERT_EQ(obs.events.size(), 1u);
  EXPECT_EQ(obs.events[0].next,
            Status::Failure);  // the forced value is observed
}

TEST(Instrumentation, TickIndexAdvancesAndNulloptHookLetsTickProceed) {
  int n = 0;
  ActionTreeFactory factory;
  factory.registerSimpleAction("two_then_ok", [&n](TreeNode&) {
    return (++n <= 1) ? Status::Running : Status::Success;
  });
  Result<Tree> built =
      factory.createTreeFromJson(R"({ "root": { "type": "two_then_ok" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  RecordingObserver obs;
  tree.setObserver(&obs);

  struct PassHook : PreTickHook {
    std::optional<Status> onPreTick(const TreeNode&,
                                    uint64_t) noexcept override {
      return std::nullopt;  // never overrides; the node ticks normally
    }
  } pass;
  tree.setPreTickHook(&pass);

  EXPECT_EQ(tree.tickOnce(), Status::Running);  // tick 1
  EXPECT_EQ(tree.tickOnce(), Status::Success);  // tick 2
  ASSERT_EQ(obs.events.size(), 2u);
  EXPECT_EQ(obs.events[0].tick, 1u);
  EXPECT_EQ(obs.events[1].tick, 2u);  // index advanced per root tick
  EXPECT_EQ(obs.events[1].next,
            Status::Success);  // nullopt hook let it proceed
}

TEST(Instrumentation, ObserverDistinguishesNodes) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  factory.registerSimpleAction("run",
                               [](TreeNode&) { return Status::Running; });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Sequence", "children": [
      { "type": "ok" }, { "type": "run" }
    ] }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  RecordingObserver obs;
  tree.setObserver(&obs);

  EXPECT_EQ(tree.tickOnce(), Status::Running);
  ASSERT_GE(obs.events.size(), 2u);
  bool distinct = false;
  for (size_t i = 1; i < obs.events.size(); ++i) {
    if (obs.events[i].uid != obs.events[0].uid) {
      distinct = true;
    }
  }
  EXPECT_TRUE(distinct);  // transitions from more than one node were observed
}

TEST(Instrumentation, PreTickOverrideForcesResultAndBypassesTick) {
  int ticks = 0;
  ActionTreeFactory factory;
  factory.registerSimpleAction("counter", [&ticks](TreeNode&) {
    ++ticks;
    return Status::Success;
  });
  Result<Tree> built =
      factory.createTreeFromJson(R"({ "root": { "type": "counter" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  ForceStatusHook hook;
  hook.forced = Status::Failure;
  tree.setPreTickHook(&hook);

  EXPECT_EQ(tree.tickOnce(), Status::Failure);  // forced, not the real Success
  EXPECT_EQ(ticks, 0);                          // tick() was bypassed
}

TEST(Instrumentation, ForcedIdleIsContractViolation) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  Result<Tree> built =
      factory.createTreeFromJson(R"({ "root": { "type": "ok" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  ForceStatusHook hook;
  hook.forced = Status::Idle;
  tree.setPreTickHook(&hook);

  EXPECT_THROW(tree.tickOnce(), LogicError);
}

TEST(Instrumentation, ForcedRunningOnConditionIsContractViolation) {
  ActionTreeFactory factory;
  factory.registerSimpleCondition("cond",
                                  [](TreeNode&) { return Status::Success; });
  Result<Tree> built =
      factory.createTreeFromJson(R"({ "root": { "type": "cond" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  ForceStatusHook hook;
  hook.forced = Status::Running;
  tree.setPreTickHook(&hook);

  EXPECT_THROW(tree.tickOnce(), LogicError);
}

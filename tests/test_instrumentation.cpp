#include <gtest/gtest.h>

#include "test_helpers.h"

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

// A hook that returns nullopt never overrides: the node ticks normally (the
// tick index advancing per root tick is covered by ObserverSeesChanges...).
TEST(Instrumentation, NulloptHookLetsTickProceed) {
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
  EXPECT_EQ(obs.events[1].next, Status::Success);  // the real tick ran
  EXPECT_EQ(n, 2);                                 // and ran twice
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

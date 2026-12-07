#include <gtest/gtest.h>

#include <limits>
#include <optional>
#include <string>

#include "test_helpers.h"

TEST(Factory, BuildsAndTicksNestedTreeFromJson) {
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

// "root" must be a tree name (string) or an inline node object.
TEST(Factory, RootWrongTypeIsError) {
  ActionTreeFactory f;
  f.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  EXPECT_FALSE(f.createTreeFromJson(R"({ "root": 123 })").hasValue());
}

TEST(Factory, UnknownNodeTypeReturnsError) {
  ActionTreeFactory factory;
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "DoesNotExist" }
  })");
  EXPECT_FALSE(built.hasValue());
}

// JSON number and bool port values are readable by type through getInput<T>.
// The internal string rendering (tree-format) is not a contract, so it is not
// asserted.
TEST(Factory, NumberAndBoolPortsReadByType) {
  ActionTreeFactory factory;
  std::optional<int> got_int, got_neg;
  std::optional<double> got_real;
  std::optional<bool> got_bool;
  std::optional<unsigned long> got_big;
  factory.registerSimpleAction("probe", [&](TreeNode& n) {
    got_int = n.getInput<int>("i");
    got_neg = n.getInput<int>("n");
    got_real = n.getInput<double>("r");
    got_bool = n.getInput<bool>("b");
    got_big = n.getInput<unsigned long>("u");
    return Status::Success;
  });
  // 64-bit on LP64 (Linux, macOS), 32-bit on LLP64 (Windows).
  const unsigned long big = std::numeric_limits<unsigned long>::max();
  Result<Tree> built = factory.createTreeFromJson(
      R"({ "root": { "type": "probe",
                     "ports": { "i": 3, "n": -5, "r": 2.5, "b": true,
                                "u": )" +
      std::to_string(big) + " } } }");
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_EQ(got_int, 3);
  EXPECT_EQ(got_neg, -5);
  EXPECT_EQ(got_real, 2.5);
  EXPECT_EQ(got_bool, true);
  EXPECT_EQ(got_big, big);
}

TEST(Factory, NameFieldAndInvalidPortType) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  Result<Tree> named = factory.createTreeFromJson(R"({
    "root": { "type": "ok", "name": "greeter" }
  })");
  ASSERT_TRUE(named.hasValue()) << named.error();
  EXPECT_EQ(named.value().root()->name(), "greeter");

  // An object port value is not a string/number/bool.
  Result<Tree> bad = factory.createTreeFromJson(R"({
    "root": { "type": "ok", "ports": { "p": { "nested": 1 } } }
  })");
  EXPECT_FALSE(bad.hasValue());
}

// Guards the built-in registration table; behavior is tested on the nodes.
TEST(Factory, BuiltinsAreRegistered) {
  ActionTreeFactory factory;
  for (const char* id : {"Sequence",
                         "SequenceWithMemory",
                         "Fallback",
                         "ReactiveSequence",
                         "ReactiveFallback",
                         "Parallel",
                         "ParallelAll",
                         "IfThenElse",
                         "WhileDoElse",
                         "Switch",
                         "TryCatch",
                         "Inverter",
                         "ForceSuccess",
                         "ForceFailure",
                         "KeepRunningUntilFailure",
                         "RunOnce",
                         "Repeat",
                         "RetryUntilSuccessful",
                         "Timeout",
                         "Delay",
                         "SetBlackboard"}) {
    EXPECT_TRUE(factory.isRegistered(id)) << id;
  }
}

TEST(Factory, ParallelAllBuildsAndReadsFailureCount) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  factory.registerSimpleAction("bad",
                               [](TreeNode&) { return Status::Failure; });
  // failure_count=2 tolerates one failing child (the default 1 would fail).
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "ParallelAll", "ports": { "failure_count": "2" },
      "children": [ { "type": "ok" }, { "type": "bad" }, { "type": "ok" } ] }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  EXPECT_EQ(tree.tickOnce(), Status::Success);  // 1 failure < threshold 2
}

TEST(SetBlackboard, StoresLiteralAndCopiesReference) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("expect", [](TreeNode& n) {
    auto a = n.getInput<std::string>("a");
    auto b = n.getInput<int>("b");
    return (a && *a == "hi" && b && *b == 7) ? Status::Success
                                             : Status::Failure;
  });
  // One SetBlackboard writes the literal "hi"; another copies "num" to "copy".
  factory.registerSimpleAction("make_num", [](TreeNode& n) {
    n.setOutput<int>("out", 7);
    return Status::Success;
  });
  auto built = factory.createTreeFromJson(R"({
    "root": { "type": "Sequence", "children": [
      { "type": "SetBlackboard", "ports": { "output_key": "msg", "value": "hi" } },
      { "type": "make_num", "ports": { "out": "{num}" } },
      { "type": "SetBlackboard",
        "ports": { "output_key": "copy", "value": "{num}" } },
      { "type": "expect", "ports": { "a": "{msg}", "b": "{copy}" } }
    ] }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

TEST(SetBlackboard, FailsWhenMisconfigured) {
  // Missing the "value" port.
  ActionTreeFactory factory;
  auto built = factory.createTreeFromJson(R"({
    "root": { "type": "SetBlackboard", "ports": { "output_key": "dst" } }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Failure);
}

TEST(SetBlackboard, FailsCopyingAbsentSource) {
  ActionTreeFactory factory;
  auto built = factory.createTreeFromJson(R"({
    "root": { "type": "SetBlackboard",
              "ports": { "output_key": "dst", "value": "{missing}" } }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Failure);
}

TEST(BuiltinChildCount, RangesAreEnforcedAtBuild) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  // IfThenElse needs 2-3 children.
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "IfThenElse", "children": [ { "type": "ok" } ] }
  })")
                   .hasValue());
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "IfThenElse", "children": [
      { "type": "ok" }, { "type": "ok" }, { "type": "ok" }, { "type": "ok" } ] }
  })")
                   .hasValue());
  // Switch needs >= 2 children (a case and a default).
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "Switch", "children": [ { "type": "ok" } ] }
  })")
                   .hasValue());
  // WhileDoElse shares IfThenElse's 2-3 range.
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "WhileDoElse", "children": [ { "type": "ok" } ] }
  })")
                   .hasValue());
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "WhileDoElse", "children": [
      { "type": "ok" }, { "type": "ok" }, { "type": "ok" }, { "type": "ok" } ] }
  })")
                   .hasValue());
  EXPECT_TRUE(factory
                  .createTreeFromJson(R"({
    "root": { "type": "WhileDoElse", "children": [
      { "type": "ok" }, { "type": "ok" } ] }
  })")
                  .hasValue());
  // TryCatch needs >= 2 (a try child plus the catch).
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "TryCatch", "children": [ { "type": "ok" } ] }
  })")
                   .hasValue());
  EXPECT_TRUE(factory
                  .createTreeFromJson(R"({
    "root": { "type": "TryCatch", "children": [
      { "type": "ok" }, { "type": "ok" } ] }
  })")
                  .hasValue());
}

// createTreeFromDefinition(TreeSet): a named root plus a SubTree with a remap;
// the subtree's write crosses into the root scope.
TEST(Factory, DefinitionTreeSetBuildsAndTicks) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("write42", [](TreeNode& n) {
    n.setOutput<int>("dst", 42);
    return Status::Success;
  });
  factory.registerSimpleAction("expect42", [](TreeNode& n) {
    auto v = n.getInput<int>("src");
    return (v && *v == 42) ? Status::Success : Status::Failure;
  });
  NodeDef sub;
  sub.type = "SubTree";
  sub.subtree_id = "Sub";
  sub.remap = {{"inner", "{outer}"}};
  NodeDef check;
  check.type = "expect42";
  check.ports = {{"src", "{outer}"}};
  NodeDef main;
  main.type = "Sequence";
  main.children = {sub, check};
  NodeDef body;
  body.type = "write42";
  body.ports = {{"dst", "{inner}"}};

  TreeSet set;
  set.trees["Main"] = main;
  set.trees["Sub"] = body;
  set.root = set.trees["Main"];

  Result<Tree> built = factory.createTreeFromDefinition(set);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_TRUE(built.value().blackboard()->contains("outer"));
}

// createTreeFromDefinition(NodeDef) over a caller-supplied blackboard: the
// literal and "{v}" ports reach the node, and the blackboard is the tree's.
TEST(Factory, DefinitionNodeDefBuildsWithPorts) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("sum_is_ten", [](TreeNode& n) {
    auto a = n.getInput<int>("a");
    auto b = n.getInput<int>("b");
    return (a && b && *a + *b == 10) ? Status::Success : Status::Failure;
  });
  auto bb = Blackboard::create();
  ASSERT_TRUE(bb->set<int>("v", 7));
  NodeDef def;
  def.type = "sum_is_ten";
  def.ports = {{"a", "3"}, {"b", "{v}"}};

  Result<Tree> built = factory.createTreeFromDefinition(def, bb);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().blackboard(), bb);
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

namespace {
// A custom node type for registerNodeType<T>; counts constructed instances.
class CountingAction : public ActionNode {
 public:
  CountingAction(const std::string& n, const NodeConfig& c) : ActionNode(n, c) {
    ++built;
  }
  static int
      built;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
  Status tick() override { return Status::Success; }
};
int CountingAction::built =
    0;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
}  // namespace

// registerNodeType<T> / registerBuilder make an id visible to isRegistered,
// and createTreeFromJson builds nodes through them.
TEST(Factory, RegisterNodeTypeAndBuilderRoundTrip) {
  ActionTreeFactory factory;
  EXPECT_FALSE(factory.isRegistered("counting"));
  EXPECT_FALSE(factory.isRegistered("flagged"));
  factory.registerNodeType<CountingAction>("counting");
  bool builder_ran = false;
  int flagged_ticks = 0;
  factory.registerBuilder(
      "flagged", [&](const std::string& name, const NodeConfig& config) {
        builder_ran = true;
        return std::make_unique<SimpleActionNode>(name, config,
                                                  [&flagged_ticks](TreeNode&) {
                                                    ++flagged_ticks;
                                                    return Status::Success;
                                                  });
      });
  EXPECT_TRUE(factory.isRegistered("counting"));
  EXPECT_TRUE(factory.isRegistered("flagged"));

  const int before = CountingAction::built;
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Sequence", "children": [
      { "type": "counting" }, { "type": "flagged", "name": "f" } ] }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(CountingAction::built, before + 1);
  EXPECT_TRUE(builder_ran);
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_EQ(flagged_ticks, 1);
  const auto& nodes = built.value().nodes();
  ASSERT_EQ(nodes.size(), 3U);
  EXPECT_EQ(nodes[1]->registrationId(), "counting");
  EXPECT_EQ(nodes[2]->name(), "f");
}

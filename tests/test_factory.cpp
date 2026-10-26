#include <gtest/gtest.h>

#include "test_helpers.h"

// A nested tree (Sequence over an Inverter) builds from JSON and ticks.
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

// JSON number and bool port values must reach a node as the same strings the
// hand-rolled parser produced: an integer without a decimal, a real via
// to_string, and a bool as "true"/"false". This pins the yyjson number path.
TEST(Factory, NumberAndBoolPortsParseToExpectedStrings) {
  ActionTreeFactory factory;
  std::string got_int, got_neg, got_real, got_bool;
  factory.registerSimpleAction("probe", [&](TreeNode& n) {
    got_int = n.getInput<std::string>("i").value_or("<none>");
    got_neg = n.getInput<std::string>("n").value_or("<none>");
    got_real = n.getInput<std::string>("r").value_or("<none>");
    got_bool = n.getInput<std::string>("b").value_or("<none>");
    return Status::Success;
  });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "probe",
              "ports": { "i": 3, "n": -5, "r": 2.5, "b": true } }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_EQ(got_int, "3");                   // positive -> uint branch
  EXPECT_EQ(got_neg, "-5");                  // negative -> sint branch
  EXPECT_EQ(got_real, std::to_string(2.5));  // same rendering as the port path
  EXPECT_EQ(got_bool, "true");
}

// A large unsigned value (> INT64_MAX) parses via the uint branch.
TEST(Factory, LargeUnsignedPortParses) {
  ActionTreeFactory factory;
  std::string got;
  factory.registerSimpleAction("probe", [&](TreeNode& n) {
    got = n.getInput<std::string>("u").value_or("<none>");
    return Status::Success;
  });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "probe", "ports": { "u": 18446744073709551615 } }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  built.value().tickOnce();
  EXPECT_EQ(got, "18446744073709551615");
}

// A node "name" is honored, and an unsupported port value type is an error.
TEST(Factory, NameFieldAndInvalidPortType) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  Result<Tree> named = factory.createTreeFromJson(R"({
    "root": { "type": "ok", "name": "greeter" }
  })");
  ASSERT_TRUE(named.hasValue()) << named.error();
  EXPECT_EQ(named.value().root()->name(), "greeter");

  // An object port value is not a string/number/bool -> error Result.
  Result<Tree> bad = factory.createTreeFromJson(R"({
    "root": { "type": "ok", "ports": { "p": { "nested": 1 } } }
  })");
  EXPECT_FALSE(bad.hasValue());
}

// The factory auto-registers every built-in node type. Their behavior is
// tested on the nodes directly; this only guards the registration table.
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
  // failure_count=2 tolerates a single failing child (the default of 1 would
  // fail here), so this also checks the port is parsed and applied.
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
  // SetBlackboard writes the literal "hi" into "msg"; a second SetBlackboard
  // copies the int entry "num" (set via a producer) into "copy".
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
  // Missing the "value" port -> Failure (misconfigured).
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
  // IfThenElse with 1 child (needs 2-3) -> build error.
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "IfThenElse", "children": [ { "type": "ok" } ] }
  })")
                   .hasValue());
  // IfThenElse with 4 children (max 3) -> build error.
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "IfThenElse", "children": [
      { "type": "ok" }, { "type": "ok" }, { "type": "ok" }, { "type": "ok" } ] }
  })")
                   .hasValue());
  // Switch with 1 child (needs >= 2: a case + default) -> build error.
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "Switch", "children": [ { "type": "ok" } ] }
  })")
                   .hasValue());
  // WhileDoElse shares IfThenElse's 2-3 range: 1 child and 4 children both
  // fail.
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
  // A valid 2-child WhileDoElse builds.
  EXPECT_TRUE(factory
                  .createTreeFromJson(R"({
    "root": { "type": "WhileDoElse", "children": [
      { "type": "ok" }, { "type": "ok" } ] }
  })")
                  .hasValue());
  // TryCatch needs >= 2 (at least one try child plus the catch): 1 child fails.
  EXPECT_FALSE(factory
                   .createTreeFromJson(R"({
    "root": { "type": "TryCatch", "children": [ { "type": "ok" } ] }
  })")
                   .hasValue());
  // A valid 2-child TryCatch builds.
  EXPECT_TRUE(factory
                  .createTreeFromJson(R"({
    "root": { "type": "TryCatch", "children": [
      { "type": "ok" }, { "type": "ok" } ] }
  })")
                  .hasValue());
}

// createTreeFromDefinition(TreeSet): a named root plus a SubTree with a
// boundary remap builds and ticks; the subtree's write crosses into the root
// scope. A build that ignored the named-tree table could not resolve "Sub".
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

// createTreeFromDefinition(NodeDef): a single anonymous tree with ports, built
// over a caller-supplied blackboard. The literal port and the "{v}" reference
// must both reach the node, and the supplied blackboard must be the tree's.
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
// A custom node type registered through registerNodeType<T>; counts how many
// instances the factory constructed.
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
// and createTreeFromJson instantiates nodes through the registered builder:
// the custom type is constructed and the custom builder runs (its flag is set
// and the node it returns is ticked).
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

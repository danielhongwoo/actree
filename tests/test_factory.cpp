#include <gtest/gtest.h>

#include "test_helpers.h"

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

// Delay is registered and builds as a one-child decorator; delay_msec 0 ticks
// the child on the first tick.
TEST(Factory, DelayBuildsAndTicksChild) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Delay", "ports": { "delay_msec": 0 },
              "children": [ { "type": "ok" } ] }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

// RunOnce is registered and builds as a one-child decorator; it ticks the child
// once and replays the latched result on later ticks.
TEST(Factory, RunOnceBuildsAndLatches) {
  ActionTreeFactory factory;
  int calls = 0;
  factory.registerSimpleAction("count", [&calls](TreeNode&) {
    ++calls;
    return Status::Success;
  });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "RunOnce", "children": [ { "type": "count" } ] }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  EXPECT_EQ(tree.tickOnce(), Status::Success);
  EXPECT_EQ(tree.tickOnce(), Status::Success);  // replay
  EXPECT_EQ(calls, 1);                          // child ticked exactly once
}

TEST(Factory, ParallelAllBuildsAndReadsFailureCount) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  factory.registerSimpleAction("bad", [](TreeNode&) { return Status::Failure; });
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

TEST(Factory, TryCatchBuildsAndRunsCatchOnFailure) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  factory.registerSimpleAction("bad", [](TreeNode&) { return Status::Failure; });
  int cleanups = 0;
  factory.registerSimpleAction("cleanup", [&cleanups](TreeNode&) {
    ++cleanups;
    return Status::Success;
  });
  // try body [ok, bad]; bad fails -> the catch (cleanup) runs, node is Failure.
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "TryCatch", "children": [
      { "type": "ok" }, { "type": "bad" }, { "type": "cleanup" } ] }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  EXPECT_EQ(tree.tickOnce(), Status::Failure);
  EXPECT_EQ(cleanups, 1);  // catch ran exactly once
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

TEST(BuiltinChildCount, IfThenElseAndSwitchRangesAreEnforced) {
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
  // WhileDoElse shares IfThenElse's 2-3 range: 1 child and 4 children both fail.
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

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

#include <gtest/gtest.h>

#include <limits>

#include "test_helpers.h"

TEST(Blackboard, PortLiteralAndReferenceResolveViaBlackboard) {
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

// A numeric port must be a whole number: a value with a numeric prefix and
// trailing text is "not a number" (nullopt), not the prefix.
TEST(Blackboard, NumericPortsRejectTrailingText) {
  auto bb = Blackboard::create();
  EXPECT_TRUE(bb->set("ref", std::string("50ms")));

  Bag b;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"frac", "1.5"}, {"unit", "50ms"},     {"ref", "{ref}"},
             {"real", "2.5"}, {"bad_real", "2.5x"}, {"neg", "-3"}};
  auto* node = b.add<Scripted>("n", c);

  EXPECT_FALSE(node->getInput<int>("frac").has_value());
  EXPECT_FALSE(node->getInput<long>("unit").has_value());
  EXPECT_FALSE(node->getInput<unsigned>("unit").has_value());
  EXPECT_FALSE(node->getInput<unsigned long>("unit").has_value());
  EXPECT_FALSE(node->getInput<int>("ref").has_value());  // via the blackboard
  EXPECT_EQ(node->getInput<double>("real").value_or(0.0), 2.5);
  EXPECT_FALSE(node->getInput<double>("bad_real").has_value());
  EXPECT_FALSE(node->getInput<float>("bad_real").has_value());
  EXPECT_EQ(node->getInput<int>("neg").value_or(0), -3);
}

// An unsigned conversion fails on a value the type cannot hold; it does not
// wrap a negative value around or truncate a too-large one.
TEST(Blackboard, UnsignedPortsRejectNegativeAndOutOfRangeValues) {
  const std::string max_unsigned =
      std::to_string(std::numeric_limits<unsigned>::max());
  // One above the unsigned maximum: fits unsigned long only where it is wider.
  const std::string above_unsigned =
      std::to_string(std::numeric_limits<unsigned>::max() + 1ULL);
  Bag b;
  NodeConfig c;
  c.ports = {{"neg", "-1"},
             {"neg_zero", "-0"},
             {"max", max_unsigned},
             {"above", above_unsigned},
             {"huge", "99999999999999999999999999"},
             {"empty", ""}};
  auto* node = b.add<Scripted>("n", c);

  EXPECT_FALSE(node->getInput<unsigned>("neg").has_value());
  EXPECT_FALSE(node->getInput<unsigned long>("neg").has_value());
  EXPECT_FALSE(node->getInput<unsigned>("neg_zero").has_value());
  EXPECT_FALSE(node->getInput<unsigned long>("neg_zero").has_value());
  EXPECT_EQ(node->getInput<unsigned>("max"),
            std::numeric_limits<unsigned>::max());
  EXPECT_FALSE(node->getInput<unsigned>("above").has_value());
  EXPECT_FALSE(node->getInput<unsigned>("huge").has_value());
  EXPECT_FALSE(node->getInput<unsigned long>("huge").has_value());
  EXPECT_FALSE(node->getInput<unsigned>("empty").has_value());
  EXPECT_FALSE(node->getInput<int>("empty").has_value());
}

// An integer port takes decimal integer notation only, and every numeric type
// fails on a value beyond its range.
TEST(Blackboard, NumericPortsRejectNonIntegerNotationAndOutOfRangeValues) {
  Bag b;
  NodeConfig c;
  c.ports = {{"dot", "3.0"},
             {"sci", "1e3"},
             {"hex", "0x10"},
             {"inf", "inf"},
             {"huge", "99999999999999999999999999"},
             {"neg_huge", "-99999999999999999999999999"},
             {"huge_real", "1e999"}};
  auto* node = b.add<Scripted>("n", c);

  for (const char* port : {"dot", "sci", "hex", "inf", "huge"}) {
    EXPECT_FALSE(node->getInput<int>(port).has_value()) << port;
    EXPECT_FALSE(node->getInput<long>(port).has_value()) << port;
    EXPECT_FALSE(node->getInput<unsigned>(port).has_value()) << port;
    EXPECT_FALSE(node->getInput<unsigned long>(port).has_value()) << port;
  }
  EXPECT_FALSE(node->getInput<int>("neg_huge").has_value());
  EXPECT_FALSE(node->getInput<long>("neg_huge").has_value());
  EXPECT_FALSE(node->getInput<float>("huge_real").has_value());
  EXPECT_FALSE(node->getInput<double>("huge_real").has_value());
  // The same text is a valid value for a floating-point port.
  EXPECT_EQ(node->getInput<double>("dot"), 3.0);
  EXPECT_EQ(node->getInput<double>("sci"), 1000.0);
}

TEST(Blackboard, ContainsAndClear) {
  auto bb = Blackboard::create();
  EXPECT_TRUE(bb->set<int>("a", 1));
  EXPECT_TRUE(bb->set<std::string>("b", "x"));
  EXPECT_TRUE(bb->contains("a"));
  EXPECT_FALSE(bb->contains("missing"));

  bb->clear();
  EXPECT_FALSE(bb->contains("a"));
  EXPECT_FALSE(bb->contains("b"));
  EXPECT_FALSE(bb->get("a").has_value());
}

// clear() removes only the local scope's private entries; it must not follow a
// bound key and erase the parent's "outer".
TEST(Blackboard, ClearDoesNotFollowBoundKeys) {
  auto root = Blackboard::create();
  ASSERT_TRUE(root->set<int>("outer", 1));
  std::unordered_map<std::string, ScopeBinding> remap;
  remap["inner"] = ScopeBinding{ScopeBinding::Kind::ParentKey, "outer"};
  auto child = Blackboard::createChild(root, remap);
  ASSERT_TRUE(child->set<int>("priv", 2));
  ASSERT_TRUE(child->contains("inner"));

  child->clear();
  EXPECT_FALSE(child->contains("priv"));
  EXPECT_TRUE(child->contains("inner"));  // still reaches the parent entry
  EXPECT_TRUE(root->contains("outer"));
  EXPECT_EQ(std::get<int>(*root->get("outer")), 1);
}

// A "{key}" lookup returns the entry as-is when stored as T, and converts it
// when stored as a string.
TEST(Blackboard, TypedLookupAsIsOrConvertedFromString) {
  auto bb = Blackboard::create();
  ASSERT_TRUE(bb->set<double>("d", 2.5));
  ASSERT_TRUE(bb->set<bool>("b", true));
  ASSERT_TRUE(bb->set<std::string>("ds", "2.5"));
  ASSERT_TRUE(bb->set<std::string>("bs", "false"));

  Bag bag;
  NodeConfig c;
  c.blackboard = bb;
  c.ports = {{"d", "{d}"}, {"b", "{b}"}, {"ds", "{ds}"}, {"bs", "{bs}"}};
  auto* node = bag.add<Scripted>("n", c);

  EXPECT_EQ(node->getInput<double>("d").value_or(0.0), 2.5);   // as-is
  EXPECT_EQ(node->getInput<bool>("b").value_or(false), true);  // as-is
  EXPECT_EQ(node->getInput<double>("ds").value_or(0.0), 2.5);  // converted
  ASSERT_TRUE(node->getInput<bool>("bs").has_value());
  EXPECT_FALSE(*node->getInput<bool>("bs"));  // converted
}

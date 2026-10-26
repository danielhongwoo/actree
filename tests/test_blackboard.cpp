#include <gtest/gtest.h>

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

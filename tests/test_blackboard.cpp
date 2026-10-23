#include <gtest/gtest.h>

#include "test_helpers.h"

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

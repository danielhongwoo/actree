#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "test_helpers.h"

//--------------------------------------------------------------------
// Node index, structure traversal, and the tick index (core spec "Node model"
// and "Status-change observation"). These are the core guarantees the monitor
// protocol builds on.

namespace {

// Registers the two constant leaves the fixtures below use.
void registerLeaves(ActionTreeFactory& factory) {
  factory.registerSimpleAction("AlwaysSuccess",
                               [](TreeNode&) { return Status::Success; });
  factory.registerSimpleAction("AlwaysFailure",
                               [](TreeNode&) { return Status::Failure; });
}

const char* const kNamedTrees = R"({
  "root": "Main",
  "trees": {
    "Main": {
      "type": "Sequence", "name": "main",
      "children": [
        { "type": "AlwaysSuccess", "name": "a" },
        { "type": "SubTree", "id": "Sub", "name": "sub1" },
        { "type": "Inverter", "name": "inv",
          "children": [ { "type": "AlwaysFailure", "name": "b" } ] },
        { "type": "SubTree", "id": "Sub", "name": "sub2" }
      ]
    },
    "Sub": {
      "type": "Fallback", "name": "sub_root",
      "children": [
        { "type": "AlwaysFailure", "name": "s1" },
        { "type": "AlwaysSuccess", "name": "s2" }
      ]
    }
  }
})";

// Walks the structure through childCount()/child(i) and returns the nodes in
// pre-order.
void preOrder(const TreeNode* node, std::vector<const TreeNode*>& out) {
  out.push_back(node);
  for (size_t i = 0; i < node->childCount(); ++i) {
    preOrder(node->child(i), out);
  }
}

std::vector<std::pair<std::string, std::string>> shape(const Tree& tree) {
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& node : tree.nodes()) {
    out.emplace_back(node->registrationId(), node->name());
  }
  return out;
}

}  // namespace

TEST(Structure, IndexIsPreOrderOfExpandedTree) {
  ActionTreeFactory factory;
  registerLeaves(factory);
  Result<Tree> built = factory.createTreeFromJson(kNamedTrees);
  ASSERT_TRUE(built.hasValue()) << built.error();
  const Tree& tree = built.value();

  // nodes()[i] has index i, and the root is 0.
  for (size_t i = 0; i < tree.nodes().size(); ++i) {
    EXPECT_EQ(tree.nodes()[i]->index(), i);
  }
  EXPECT_EQ(tree.root()->index(), 0u);

  // The traversal through child(i) visits exactly the nodes() order, so the
  // index is the pre-order position of the fully expanded graph.
  std::vector<const TreeNode*> visited;
  preOrder(tree.root(), visited);
  ASSERT_EQ(visited.size(), tree.nodes().size());
  for (size_t i = 0; i < visited.size(); ++i) {
    EXPECT_EQ(visited[i], tree.nodes()[i].get());
  }

  // The expanded shape: both SubTree instances are inlined, each SubTree node
  // keeps its own index and its body root is index + 1.
  const std::vector<std::pair<std::string, std::string>> expected = {
      {"Sequence", "main"},    {"AlwaysSuccess", "a"},
      {"SubTree", "sub1"},     {"Fallback", "sub_root"},
      {"AlwaysFailure", "s1"}, {"AlwaysSuccess", "s2"},
      {"Inverter", "inv"},     {"AlwaysFailure", "b"},
      {"SubTree", "sub2"},     {"Fallback", "sub_root"},
      {"AlwaysFailure", "s1"}, {"AlwaysSuccess", "s2"},
  };
  ASSERT_EQ(tree.nodes().size(), expected.size()) << "expanded graph size";
  EXPECT_EQ(shape(tree), expected);

  const TreeNode* sub1 = tree.nodes()[2].get();
  ASSERT_EQ(sub1->childCount(), 1u);
  EXPECT_EQ(sub1->child(0)->index(), sub1->index() + 1);
  EXPECT_EQ(sub1->category(), NodeCategory::Decorator);

  // Parents precede children; siblings ascend.
  const TreeNode* main = tree.root();
  ASSERT_EQ(main->childCount(), 4u);
  size_t previous = main->index();
  for (size_t i = 0; i < main->childCount(); ++i) {
    EXPECT_GT(main->child(i)->index(), previous);
    previous = main->child(i)->index();
  }
}

// The same expanded graph written differently: other instance names and port
// values and an extra named tree nobody references. The index assignment must
// depend on none of that.
const char* const kSameGraphOtherSpelling = R"({
  "root": "Entry",
  "trees": {
    "Unused": { "type": "AlwaysFailure", "name": "never-built" },
    "Entry": {
      "type": "Sequence", "name": "renamed",
      "children": [
        { "type": "AlwaysSuccess", "name": "a2", "ports": { "x": "1" } },
        { "type": "SubTree", "id": "Body" },
        { "type": "Inverter",
          "children": [ { "type": "AlwaysFailure", "name": "b2" } ] },
        { "type": "SubTree", "id": "Body", "name": "second" }
      ]
    },
    "Body": {
      "type": "Fallback",
      "children": [ { "type": "AlwaysFailure" }, { "type": "AlwaysSuccess" } ]
    }
  }
})";

std::vector<std::string> registrationIds(const Tree& tree) {
  std::vector<std::string> out;
  for (const auto& node : tree.nodes()) {
    out.push_back(node->registrationId());
  }
  return out;
}

TEST(Structure, SameExpandedGraphGivesSameIndicesAcrossBuildPaths) {
  ActionTreeFactory factory;
  registerLeaves(factory);
  Result<Tree> from_json = factory.createTreeFromJson(kNamedTrees);
  ASSERT_TRUE(from_json.hasValue()) << from_json.error();
  const std::vector<std::string> reference = registrationIds(from_json.value());

  // The TreeSet path with a differently spelled definition of the same graph.
  Result<TreeSet> parsed =
      ActionTreeFactory::parseDefinitionFromJson(kSameGraphOtherSpelling);
  ASSERT_TRUE(parsed.hasValue()) << parsed.error();
  Result<Tree> from_set = factory.createTreeFromDefinition(parsed.value());
  ASSERT_TRUE(from_set.hasValue()) << from_set.error();
  EXPECT_EQ(registrationIds(from_set.value()), reference);

  // The single NodeDef path: a self-contained tree with the body inlined in
  // place of each SubTree (the SubTree node itself is then absent, so the
  // graph differs by exactly those two nodes).
  Result<TreeSet> inline_set = ActionTreeFactory::parseDefinitionFromJson(R"({
    "root": { "type": "Sequence", "children": [
      { "type": "AlwaysSuccess" },
      { "type": "Fallback", "children": [
        { "type": "AlwaysFailure" }, { "type": "AlwaysSuccess" } ] },
      { "type": "Inverter", "children": [ { "type": "AlwaysFailure" } ] },
      { "type": "Fallback", "children": [
        { "type": "AlwaysFailure" }, { "type": "AlwaysSuccess" } ] } ] } })");
  ASSERT_TRUE(inline_set.hasValue()) << inline_set.error();
  Result<Tree> from_node_def =
      factory.createTreeFromDefinition(inline_set.value());
  ASSERT_TRUE(from_node_def.hasValue()) << from_node_def.error();
  std::vector<std::string> expected_inline = reference;
  expected_inline.erase(expected_inline.begin() + 8);  // "SubTree" (second)
  expected_inline.erase(expected_inline.begin() + 2);  // "SubTree" (first)
  EXPECT_EQ(registrationIds(from_node_def.value()), expected_inline);
  for (size_t i = 0; i < from_node_def.value().nodes().size(); ++i) {
    EXPECT_EQ(from_node_def.value().nodes()[i]->index(), i);
  }
}

TEST(Structure, TraversalAccessorsHandleEveryCategory) {
  ActionTreeFactory factory;
  registerLeaves(factory);
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Sequence", "children": [
      { "type": "Inverter", "children": [ { "type": "AlwaysSuccess" } ] },
      { "type": "AlwaysFailure" } ] } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  const Tree& tree = built.value();

  const TreeNode* sequence = tree.root();
  const TreeNode* inverter = sequence->child(0);
  const TreeNode* leaf = sequence->child(1);
  ASSERT_NE(inverter, nullptr);
  ASSERT_NE(leaf, nullptr);

  EXPECT_EQ(sequence->childCount(), 2u);
  EXPECT_EQ(sequence->child(2), nullptr);  // out of range: nullptr, no throw
  EXPECT_EQ(inverter->childCount(), 1u);
  EXPECT_EQ(inverter->child(1), nullptr);
  EXPECT_EQ(leaf->childCount(), 0u);
  EXPECT_EQ(leaf->child(0), nullptr);
}

TEST(Structure, DetachedNodesHaveIndexZeroButRealChildren) {
  Bag bag;
  auto* leaf = bag.add<Scripted>("alone", cfg());
  EXPECT_EQ(leaf->index(), 0u);
  EXPECT_EQ(leaf->childCount(), 0u);
  EXPECT_EQ(leaf->child(0), nullptr);

  auto* seq = bag.add<SequenceNode>("seq", cfg());
  auto* other = bag.add<Scripted>("other", cfg());
  seq->addChild(leaf);
  seq->addChild(other);
  EXPECT_EQ(seq->index(), 0u);  // no tree: the index carries no meaning
  EXPECT_EQ(seq->childCount(), 2u);
  EXPECT_EQ(seq->child(1), other);
  EXPECT_EQ(seq->child(2), nullptr);
}

TEST(Structure, MovingATreeKeepsNodeAddressesAndEmptiesTheSource) {
  ActionTreeFactory factory;
  registerLeaves(factory);
  Result<Tree> built = factory.createTreeFromJson(
      R"({ "root": { "type": "Inverter",
                     "children": [ { "type": "AlwaysSuccess" } ] } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree source = std::move(built.value());
  std::vector<const TreeNode*> before;
  for (const auto& node : source.nodes()) {
    before.push_back(node.get());
  }
  const TreeNode* root_before = source.root();

  Tree moved = std::move(source);
  ASSERT_EQ(moved.nodes().size(), before.size());
  for (size_t i = 0; i < before.size(); ++i) {
    EXPECT_EQ(moved.nodes()[i].get(), before[i]);
    EXPECT_EQ(moved.nodes()[i]->index(), i);
  }
  EXPECT_EQ(moved.root(), root_before);
  EXPECT_EQ(moved.root()->child(0), before[1]);
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_TRUE(source.nodes().empty());
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(source.root(), nullptr);
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(source.tickIndex(), 0u);
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(source.tickTime(), std::chrono::nanoseconds(0));

  // Move assignment behaves the same way.
  Tree assigned;
  assigned = std::move(moved);
  ASSERT_EQ(assigned.nodes().size(), before.size());
  for (size_t i = 0; i < before.size(); ++i) {
    EXPECT_EQ(assigned.nodes()[i].get(), before[i]);
  }
  EXPECT_EQ(assigned.root(), root_before);
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_TRUE(moved.nodes().empty());
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(moved.root(), nullptr);
}

//--------------------------------------------------------------------
// Tick index.

namespace {
struct TickRecorder : TreeObserver {
  std::vector<uint64_t> ticks;
  void onStatusChange(const TreeNode&, Status, Status,
                      uint64_t tick) noexcept override {
    ticks.push_back(tick);
  }
};
}  // namespace

TEST(TickIndex, StartsAtZeroAdvancesPerRootTickAndIsCarriedByHalt) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("forever_running",
                               [](TreeNode&) { return Status::Running; });
  Result<Tree> built = factory.createTreeFromJson(
      R"({ "root": { "type": "forever_running" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  TickRecorder obs;
  tree.setObserver(&obs);

  EXPECT_EQ(tree.tickIndex(), 0u);
  tree.tickOnce();
  EXPECT_EQ(tree.tickIndex(), 1u);
  ASSERT_EQ(obs.ticks.size(), 1u);  // Idle -> Running
  EXPECT_EQ(obs.ticks[0], 1u);
  tree.tickOnce();  // stays Running: no notification, index still advances
  EXPECT_EQ(tree.tickIndex(), 2u);
  ASSERT_EQ(obs.ticks.size(), 1u);

  tree.halt();  // between root ticks: notified with the last tick index
  ASSERT_EQ(obs.ticks.size(), 2u);
  EXPECT_EQ(obs.ticks[1], 2u);
  EXPECT_EQ(tree.tickIndex(), 2u);
}

TEST(TickIndex, HaltBeforeTheFirstTickCarriesZero) {
  ActionTreeFactory factory;
  registerLeaves(factory);
  Result<Tree> built =
      factory.createTreeFromJson(R"({ "root": { "type": "AlwaysSuccess" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  TickRecorder obs;
  tree.setObserver(&obs);
  // Force a non-Idle status without a root tick, then halt between ticks.
  tree.root()->executeTick();  // not a root tick: index stays 0
  EXPECT_EQ(tree.tickIndex(), 0u);
  tree.halt();
  ASSERT_EQ(obs.ticks.size(), 2u);  // Idle -> Success, Success -> Idle
  EXPECT_EQ(obs.ticks[0], 0u);
  EXPECT_EQ(obs.ticks[1], 0u);
}

TEST(TickIndex, AnExceptionTickKeepsTheAdvancedIndexAndTickTime) {
  ActionTreeFactory factory;
  factory.registerSimpleAction("broken",
                               [](TreeNode&) { return Status::Idle; });
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  // A Sequence whose first child misbehaves: the root tick throws after the
  // first child's contract violation.
  Result<Tree> built = factory.createTreeFromJson(
      R"({ "root": { "type": "Sequence",
                     "children": [ { "type": "broken" }, { "type": "ok" } ] } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  Tree& tree = built.value();
  ManualClock clock;
  tree.setClock(&clock);
  TickRecorder obs;
  tree.setObserver(&obs);

  clock.set(std::chrono::milliseconds(0));
  EXPECT_THROW(tree.tickOnce(), LogicError);
  EXPECT_EQ(tree.tickIndex(), 1u);
  EXPECT_EQ(tree.tickTime(), std::chrono::nanoseconds(0));

  clock.set(std::chrono::milliseconds(5));
  EXPECT_THROW(tree.tickOnce(), LogicError);
  EXPECT_EQ(tree.tickIndex(), 2u);  // kept although the tick threw
  EXPECT_EQ(tree.tickTime(), std::chrono::milliseconds(5));

  // A tree without a root never starts a tick: nothing advances.
  Tree empty;
  EXPECT_THROW(empty.tickOnce(), LogicError);
  EXPECT_EQ(empty.tickIndex(), 0u);
}

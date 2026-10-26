#include <gtest/gtest.h>

#include "test_helpers.h"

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

TEST(Subtree, RemapWritePropagatesToParent) {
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

TEST(TreeDepth, ExceedingMaxDepthIsBuildError) {
  // The build rejects a tree deeper than the depth bound (1000). Build a
  // decorator chain just past it through the in-memory API.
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
  // body (which governs its own re-entry). The body alternates its result, so
  // a SubTree that replayed its first result would return Success twice.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub" },
      "Sub": { "type": "alternate" }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  int calls = 0;
  factory.registerSimpleAction("alternate", [&calls](TreeNode&) {
    return (calls++ % 2 == 0) ? Status::Success : Status::Failure;
  });
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_EQ(built.value().tickOnce(), Status::Failure);
  EXPECT_EQ(calls, 2);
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

TEST(SetBlackboard, FailsWritingReadOnlyLiteralBoundKey) {
  // Inside the subtree, "k" is bound at the boundary to the literal "5", which
  // is read-only. A SetBlackboard writing "k" must be rejected -> Failure.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub", "remap": { "k": "5" } },
      "Sub": { "type": "SetBlackboard",
               "ports": { "output_key": "k", "value": "9" } }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Failure);
}

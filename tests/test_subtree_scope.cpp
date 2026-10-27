#include <gtest/gtest.h>

#include <array>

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

// With a `trees` table, the entry document's `root` must be a string naming a
// tree: an inline root node alongside `trees`, or no root at all, is an error.
TEST(Subtree, RootWithTreesMustNameATree) {
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> inline_root = factory.createTreeFromJson(R"({
    "root": { "type": "always_ok" },
    "trees": { "Main": { "type": "always_ok" } }
  })");
  ASSERT_FALSE(inline_root.hasValue());
  EXPECT_NE(inline_root.error().find("must be a string naming a tree"),
            std::string::npos);
  Result<Tree> no_root = factory.createTreeFromJson(R"({
    "trees": { "Main": { "type": "always_ok" } }
  })");
  ASSERT_FALSE(no_root.hasValue());
  EXPECT_NE(no_root.error().find("must be a string naming a tree"),
            std::string::npos);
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

TEST(Subtree, RemapReadSeesParentValue) {
  // The READ direction of a binding: "outer" is set in the root scope before
  // the first tick; the subtree reads "{inner}" (bound to "{outer}") and must
  // see that value. A write-only remap (one that only propagates setOutput
  // outward) would make expect42 read nullopt -> Failure.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub", "remap": { "inner": "{outer}" } },
      "Sub": { "type": "expect42", "ports": { "src": "{inner}" } }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  auto bb = Blackboard::create();
  ASSERT_TRUE(bb->set<int>("outer", 42));
  Result<Tree> built = factory.createTreeFromJson(json, bb);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

TEST(Subtree, TwoInstancesHaveIndependentScopes) {
  // Two instances of the same named tree each run "expect_absent(k) then
  // write42(k)" on a private key. The second instance must not see the
  // first's write (independent child scopes), and the parent sees neither.
  // Sharing one scope between instances (or reusing the parent scope) would
  // make the second expect_absent fail.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "Sequence", "children": [
        { "type": "SubTree", "id": "Sub", "name": "first" },
        { "type": "SubTree", "id": "Sub", "name": "second" },
        { "type": "expect_absent", "ports": { "x": "{k}" } }
      ] },
      "Sub": { "type": "Sequence", "children": [
        { "type": "expect_absent", "ports": { "x": "{k}" } },
        { "type": "write42", "ports": { "dst": "{k}" } }
      ] }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_FALSE(built.value().blackboard()->contains("k"));
}

TEST(Subtree, LiteralBoundSourceIsCopiedAsString) {
  // SetBlackboard copies "{src}" where "src" is bound to the literal "7" at
  // the boundary: a literal binding reads as a string and is copied as such.
  // The destination "dst" is bound to the root key "out" so the stored
  // alternative can be inspected: it must be std::string, not an int (an
  // implementation that pre-converted the literal would store a number).
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub",
                "remap": { "src": "7", "dst": "{out}" } },
      "Sub": { "type": "SetBlackboard",
               "ports": { "output_key": "dst", "value": "{src}" } }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  auto v = built.value().blackboard()->get("out");
  ASSERT_TRUE(v.has_value());
  ASSERT_TRUE(std::holds_alternative<std::string>(*v));
  EXPECT_EQ(std::get<std::string>(*v), "7");
}

TEST(Subtree, TransitiveCycleIsBuildError) {
  // A -> B -> A: the cycle is only visible transitively. The error must be
  // the cycle error itself, not a side effect such as the depth bound being
  // hit by unbounded expansion (which is what skipping the cycle check would
  // produce).
  const std::string json = R"({
    "root": "A",
    "trees": {
      "A": { "type": "Sequence", "children": [
        { "type": "always_ok" }, { "type": "SubTree", "id": "B" } ] },
      "B": { "type": "SubTree", "id": "A" }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_FALSE(built.hasValue());
  EXPECT_NE(built.error().find("cycle"), std::string::npos) << built.error();
}

TEST(Subtree, NameDefaultsToId) {
  // A SubTree without "name" is named after its "id"; an explicit "name" is
  // honored. Both instances are visible through tree.nodes(). An
  // implementation naming the instance "SubTree" (the type) would fail.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "Sequence", "children": [
        { "type": "SubTree", "id": "Sub" },
        { "type": "SubTree", "id": "Sub", "name": "second" }
      ] },
      "Sub": { "type": "always_ok" }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  std::vector<std::string> names;
  for (const auto& n : built.value().nodes()) {
    if (n->registrationId() == "SubTree") {
      names.push_back(n->name());
    }
  }
  ASSERT_EQ(names.size(), 2U);
  EXPECT_EQ(names[0], "Sub");
  EXPECT_EQ(names[1], "second");
}

TEST(Subtree, DeadRemapEntryAndEmptyRemapAreAccepted) {
  // A remap entry for a key the subtree never references is accepted (a dead
  // mapping is not an error), and "remap": {} behaves like an absent remap
  // (full isolation). In both cases "secret" stays private and the dead
  // target "never" is not created in the parent.
  const std::array<const char*, 2> docs = {
      R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub",
                "remap": { "unused": "{never}" } },
      "Sub": { "type": "write42", "ports": { "dst": "{secret}" } }
    }
  })",
      R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub", "remap": {} },
      "Sub": { "type": "write42", "ports": { "dst": "{secret}" } }
    }
  })"};
  for (const char* json : docs) {
    ActionTreeFactory factory;
    registerScopeNodes(factory);
    Result<Tree> built = factory.createTreeFromJson(json);
    ASSERT_TRUE(built.hasValue()) << built.error();
    EXPECT_EQ(built.value().tickOnce(), Status::Success);
    EXPECT_FALSE(built.value().blackboard()->contains("secret"));
    EXPECT_FALSE(built.value().blackboard()->contains("never"));
  }
}

namespace {
// Finds the single node registered as `id` in the tree, or nullptr.
TreeNode* findByRegistrationId(const Tree& tree, const std::string& id) {
  for (const auto& n : tree.nodes()) {
    if (n->registrationId() == id) {
      return n.get();
    }
  }
  return nullptr;
}
}  // namespace

TEST(Subtree, HaltIsNoOpWhenBodyIdle) {
  // Before any tick the body is Idle: halting the tree must not halt the body
  // leaf (its halt count stays 0) and the SubTree stays Idle. A SubTree halt
  // that unconditionally halts its body would bump the count.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub" },
      "Sub": { "type": "scripted" }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  factory.registerNodeType<Scripted>("scripted");
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  auto* body =
      static_cast<Scripted*>(findByRegistrationId(built.value(), "scripted"));
  ASSERT_NE(body, nullptr);
  built.value().halt();
  EXPECT_EQ(body->halts, 0);
  EXPECT_EQ(body->status(), Status::Idle);
  EXPECT_EQ(built.value().root()->status(), Status::Idle);
}

// After the body returned a terminal status, a SubTree halt follows the
// general halt contract (core.md "Subtrees"): the terminal body is halted and
// both reset to Idle. Only RunOnce retains a result across halt(). Catches:
// treating a terminal body as "nothing to halt" (the old no-op reading).
TEST(Subtree, HaltResetsTerminalBody) {
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Sub" },
      "Sub": { "type": "scripted" }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  factory.registerNodeType<Scripted>("scripted");
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_TRUE(built.hasValue()) << built.error();
  auto* body =
      static_cast<Scripted*>(findByRegistrationId(built.value(), "scripted"));
  ASSERT_NE(body, nullptr);
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  built.value().halt();
  EXPECT_EQ(body->halts, 1);
  EXPECT_EQ(body->status(), Status::Idle);
  EXPECT_EQ(built.value().root()->status(), Status::Idle);
}

TEST(Subtree, UnknownNameInSingleTreeFormIsBuildError) {
  // In a single-tree document there is no "trees" object, so any SubTree
  // reference is unknown: both the inline-root form and the bare-node form
  // must fail at build (not silently expand to nothing).
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  EXPECT_FALSE(factory
                   .createTreeFromJson(
                       R"({ "root": { "type": "SubTree", "id": "Nope" } })")
                   .hasValue());
  EXPECT_FALSE(
      factory.createTreeFromJson(R"({ "type": "SubTree", "id": "Nope" })")
          .hasValue());
}

TEST(Subtree, IllFormedReferencedTreeIsBuildError) {
  // The root tree is well-formed, but the referenced tree holds an IfThenElse
  // with a single child (needs 2-3). The referenced tree's nodes are validated
  // at build like any other, so creation must fail.
  const std::string json = R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "Sequence", "children": [
        { "type": "always_ok" }, { "type": "SubTree", "id": "Bad" } ] },
      "Bad": { "type": "IfThenElse", "children": [ { "type": "always_ok" } ] }
    }
  })";
  ActionTreeFactory factory;
  registerScopeNodes(factory);
  EXPECT_FALSE(factory.createTreeFromJson(json).hasValue());
}

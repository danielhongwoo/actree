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

TEST(Factory, SubTreeIsABuiltinIdAndRegisteredIdsCannotBeReplaced) {
  ActionTreeFactory factory;
  EXPECT_TRUE(factory.isRegistered("SubTree"));
  const ActionTreeFactory::Builder builder = [](const std::string& name,
                                                const NodeConfig& config) {
    return std::make_unique<SimpleActionNode>(
        name, config, [](TreeNode&) { return Status::Success; });
  };
  EXPECT_THROW(factory.registerBuilder("SubTree", builder), LogicError);
  EXPECT_THROW(factory.registerBuilder("Sequence", builder), LogicError);
  factory.registerBuilder("mine", builder);
  EXPECT_THROW(factory.registerBuilder("mine", builder), LogicError);
}

// A number port value is kept as written, so it reaches the node without the
// precision loss of a fixed-decimal rendering.
TEST(Factory, NumberPortKeepsItsWrittenNotation) {
  ActionTreeFactory factory;
  std::optional<double> tiny, precise;
  std::optional<std::string> tiny_text, padded_text, remapped_text;
  std::optional<int> whole_real, negative_zero;
  factory.registerSimpleAction("probe", [&](TreeNode& n) {
    tiny = n.getInput<double>("tiny");
    tiny_text = n.getInput<std::string>("tiny");
    precise = n.getInput<double>("precise");
    padded_text = n.getInput<std::string>("padded");
    remapped_text = n.getInput<std::string>("remapped");
    whole_real = n.getInput<int>("whole_real");
    negative_zero = n.getInput<int>("negative_zero");
    return Status::Success;
  });
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": "Main",
    "trees": {
      "Main": { "type": "SubTree", "id": "Probe", "remap": { "k": 0.10 } },
      "Probe": { "type": "probe", "ports": {
        "tiny": 1e-7, "precise": 123456789.123456789, "padded": 0.10,
        "remapped": "{k}", "whole_real": 3.0, "negative_zero": -0 } }
    }
  })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
  EXPECT_EQ(tiny, 1e-7);
  EXPECT_EQ(tiny_text, "1e-7");
  EXPECT_EQ(precise, 123456789.123456789);
  EXPECT_EQ(padded_text, "0.10");
  EXPECT_EQ(remapped_text, "0.10");  // a remap literal follows the same rule
  EXPECT_FALSE(whole_real.has_value());  // "3.0" is not an integer notation
  EXPECT_EQ(negative_zero, 0);
}

namespace {
ActionTreeFactory strictFactory() {
  ActionTreeFactory factory;
  factory.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
  return factory;
}

// Builds `json` and expects an error whose message contains `reason`. Pass a
// fragment only the intended check produces, so the test fails if a later
// check rejects the document instead.
void expectRejected(const std::string& json, const std::string& reason) {
  ActionTreeFactory factory = strictFactory();
  Result<Tree> built = factory.createTreeFromJson(json);
  ASSERT_FALSE(built.hasValue()) << "accepted: " << json;
  EXPECT_NE(built.error().find(reason), std::string::npos)
      << "error [" << built.error() << "] does not contain [" << reason << "]";
}
}  // namespace

TEST(StrictDocument, UndefinedFieldIsError) {
  expectRejected(R"({ "root": { "type": "Sequence", "childern": [] } })",
                 R"(unknown field "childern")");
  expectRejected(R"({ "root": { "type": "ok" }, "tree": {} })",
                 R"(unknown field "tree" at the document top level)");
  // In the bare form the top-level object is a node.
  expectRejected(R"({ "type": "ok", "comment": "x" })",
                 R"(unknown field "comment" in node [ok])");
  // `include` makes it a document, where node fields are undefined.
  expectRejected(R"({ "include": [], "type": "ok" })",
                 R"(unknown field "type" at the document top level)");
}

TEST(StrictDocument, MisplacedFieldIsError) {
  const std::string subtree_with = R"({ "root": "Main", "trees": {
      "Sub": { "type": "ok" },
      "Main": { "type": "SubTree", "id": "Sub", )";
  const std::string not_in_subtree = "is not allowed in a SubTree node";
  expectRejected(subtree_with + R"("ports": { "p": 1 } } } })",
                 R"(field "ports" )" + not_in_subtree);
  const std::string subtree_only = "is only allowed in a SubTree node";
  expectRejected(R"({ "root": { "type": "ok", "id": "Sub" } })",
                 R"(field "id" )" + subtree_only);
  // The check is on the presence of the field, so an empty value is rejected.
  expectRejected(subtree_with + R"("ports": {} } } })",
                 R"(field "ports" )" + not_in_subtree);
  expectRejected(subtree_with + R"("children": [] } } })",
                 R"(field "children" )" + not_in_subtree);
  expectRejected(R"({ "root": { "type": "ok", "remap": {} } })",
                 R"(field "remap" )" + subtree_only);
}

TEST(StrictDocument, WrongFieldTypeIsError) {
  expectRejected(R"({ "root": { "type": 5 } })", R"(string field "type")");
  expectRejected(R"({ "root": { "type": "ok", "name": 5 } })",
                 R"(field "name" must be a string)");
  expectRejected(R"({ "root": { "type": "ok", "ports": [] } })",
                 R"(field "ports" must be an object)");
  expectRejected(R"({ "root": { "type": "ok", "ports": { "p": null } } })",
                 "port value must be");
  expectRejected(R"({ "root": { "type": "ok", "ports": { "p": [1] } } })",
                 "port value must be");
  expectRejected(R"({ "root": { "type": "ok", "children": {} } })",
                 R"(field "children" must be an array)");
  expectRejected(R"({ "root": { "type": "SubTree", "id": 5 } })",
                 R"(field "id" must be a string)");
  expectRejected(R"({ "root": { "type": "SubTree", "id": "S", "remap": [] } })",
                 R"(field "remap" must be an object)");
  expectRejected(R"({ "root": { "type": "ok" }, "trees": [] })",
                 R"(field "trees" must be an object)");
}

TEST(StrictDocument, DuplicateKeyIsError) {
  expectRejected(R"({ "root": { "type": "ok" }, "root": { "type": "ok" } })",
                 R"(duplicate field "root" at the document top level)");
  expectRejected(R"({ "root": { "type": "ok", "name": "a", "name": "b" } })",
                 R"(duplicate field "name" in node [ok])");
  expectRejected(R"({ "root": { "type": "ok", "ports": { "p": 1, "p": 2 } } })",
                 R"(duplicate key "p" in "ports")");
  // Keys are compared after escapes are decoded: the second key is an escaped
  // "p".
  expectRejected(
      R"({ "root": { "type": "ok", "ports": { "p": 1, "\u0070": 2 } } })",
      R"(duplicate key "p" in "ports")");
  expectRejected(
      R"({ "root": { "type": "ok", "name": "a", "n\u0061me": "b" } })",
      R"(duplicate field "name" in node [ok])");
  expectRejected(R"({ "root": "Main", "trees": {
      "Sub": { "type": "ok" },
      "Main": { "type": "SubTree", "id": "Sub",
                "remap": { "k": "{a}", "k": "{b}" } } } })",
                 R"(duplicate key "k" in "remap")");
  expectRejected(R"({ "root": "Main", "trees": {
      "Main": { "type": "ok" }, "Main": { "type": "ok" } } })",
                 "duplicate tree name [Main] within one document");
}

TEST(StrictDocument, TopLevelMustBeAnObjectWithItsRequiredFields) {
  expectRejected("[]", "must be a JSON object");
  expectRejected("3", "must be a JSON object");
  expectRejected("{}", R"(requires a string field "type")");
  expectRejected(R"({ "root": { "name": "n" } })",
                 R"(requires a string field "type")");
  expectRejected(R"({ "root": { "type": "SubTree" } })",
                 R"(a SubTree node requires a string field "id")");
}

// The checks cover every reader of document text and every reached document,
// including the parts of an included document that are never built.
TEST(StrictDocument, AppliesToDefinitionParsingAndIncludedDocuments) {
  ActionTreeFactory factory = strictFactory();
  EXPECT_FALSE(ActionTreeFactory::parseDefinitionFromJson(
                   R"({ "root": { "type": "ok", "x": 1 } })")
                   .hasValue());

  const std::string entry =
      R"({ "include": ["lib"], "root": { "type": "ok" } })";
  const auto build_with = [&](const std::string& library) {
    const SourceResolver resolver =
        [&](const std::string&,
            const std::string&) -> Result<ResolvedDocument> {
      return ResolvedDocument{"lib", library};
    };
    return factory.createTreeFromJson(entry, resolver);
  };
  // An ignored root and a bare document are checked for fields...
  EXPECT_FALSE(
      build_with(R"({ "root": { "type": "ok", "x": 1 } })").hasValue());
  EXPECT_FALSE(build_with(R"({ "type": "ok", "x": 1 })").hasValue());
  EXPECT_FALSE(build_with("[]").hasValue());
  // ...but are not built, so an unregistered type in them is not an error.
  EXPECT_TRUE(
      build_with(R"({ "root": { "type": "unregistered" } })").hasValue());
  EXPECT_TRUE(build_with(R"({ "type": "unregistered" })").hasValue());
  // A document with only an empty `include` contributes nothing.
  EXPECT_TRUE(build_with(R"({ "include": [] })").hasValue());
}

// A required field is checked when the text is read, so a SubTree without
// `id` is rejected even in a tree that is never built.
TEST(StrictDocument, MissingSubTreeIdIsErrorEvenWhenNotBuilt) {
  const std::string reason = R"(a SubTree node requires a string field "id")";
  expectRejected(R"({ "root": "Main", "trees": {
      "Main": { "type": "ok" }, "Unused": { "type": "SubTree" } } })",
                 reason);
  Result<TreeSet> parsed = ActionTreeFactory::parseDefinitionFromJson(
      R"({ "root": { "type": "SubTree" } })");
  ASSERT_FALSE(parsed.hasValue());
  EXPECT_NE(parsed.error().find(reason), std::string::npos) << parsed.error();
}

// Source nesting is bounded when the text is read, before anything is built,
// so a deeply nested document is an error and not a stack overflow.
TEST(StrictDocument, NestingBeyondTheMaxDepthIsErrorWhenParsed) {
  const auto nested = [](int decorators) {
    std::string json;
    for (int i = 0; i < decorators; ++i) {
      json += R"({"type":"Inverter","children":[)";
    }
    json += R"({"type":"ok"})";
    for (int i = 0; i < decorators; ++i) {
      json += "]}";
    }
    return json;
  };
  const auto parses = [](const std::string& json) {
    return ActionTreeFactory::parseDefinitionFromJson(json).hasValue();
  };
  EXPECT_TRUE(parses(nested(1000)));
  EXPECT_FALSE(parses(nested(1001)));
  EXPECT_FALSE(parses(nested(100000)));
}

// A NodeDef has no "absent field", so the placement rule is judged by
// non-empty values.
TEST(StrictDocument, DefinitionRejectsMisplacedValues) {
  ActionTreeFactory factory = strictFactory();
  NodeDef leaf;
  leaf.type = "ok";
  const auto build = [&](const NodeDef& root) {
    TreeSet set;
    set.root = root;
    set.trees["Sub"] = leaf;
    return factory.createTreeFromDefinition(set);
  };
  NodeDef subtree;
  subtree.type = "SubTree";
  subtree.subtree_id = "Sub";
  EXPECT_TRUE(build(subtree).hasValue());

  NodeDef with_ports = subtree;
  with_ports.ports = {{"p", "1"}};
  EXPECT_FALSE(build(with_ports).hasValue());
  NodeDef with_children = subtree;
  with_children.children.push_back(leaf);
  EXPECT_FALSE(build(with_children).hasValue());
  NodeDef without_id = subtree;
  without_id.subtree_id.clear();
  EXPECT_FALSE(build(without_id).hasValue());

  NodeDef with_id = leaf;
  with_id.subtree_id = "Sub";
  EXPECT_FALSE(build(with_id).hasValue());
  NodeDef with_remap = leaf;
  with_remap.remap = {{"k", "{a}"}};
  EXPECT_FALSE(build(with_remap).hasValue());
}

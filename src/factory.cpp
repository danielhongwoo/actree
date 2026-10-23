#include "actree/factory.h"

#include <cmath>
#include <string>

#include "actree/control_nodes.h"
#include "actree/decorator_nodes.h"
#include "actree/json.h"

namespace actree {
namespace {
// Upper bound on the fully expanded tree depth (subtree expansion inlines named
// trees, so this is checked against the expanded graph, not the source
// nesting). Bounds stack usage for both build and tick-time traversal.
constexpr int kMaxTreeDepth = 1000;

template <typename T>
ActionTreeFactory::Builder makeBuilder() {
  return [](const std::string& name, const NodeConfig& config) {
    return std::make_unique<T>(name, config);
  };
}

std::string jsonScalarToString(const JsonValue& v) {
  switch (v.type) {
    case JsonValue::Type::String:
      return v.string;
    case JsonValue::Type::Bool:
      return v.boolean ? "true" : "false";
    case JsonValue::Type::Number: {
      double d = v.number;
      if (std::floor(d) == d && std::abs(d) < 1e15) {
        return std::to_string(static_cast<long long>(d));
      }
      return std::to_string(d);
    }
    default:
      throw RuntimeError("port value must be a string, number or bool");
  }
}

void parsePortMap(const JsonValue& obj, PortsRemapping& out) {
  for (const auto& [key, value] : obj.object) {
    out[key] = jsonScalarToString(value);
  }
}

NodeDef jsonToNodeDef(const JsonValue& node) {
  if (!node.isObject()) {
    throw RuntimeError("a tree node must be a JSON object");
  }
  NodeDef def;
  const JsonValue* type = node.find("type");
  if (!type || !type->isString()) {
    throw RuntimeError("a tree node requires a string field \"type\"");
  }
  def.type = type->string;

  if (const JsonValue* name = node.find("name"); name && name->isString()) {
    def.name = name->string;
  }
  if (const JsonValue* ports = node.find("ports"); ports && ports->isObject()) {
    parsePortMap(*ports, def.ports);
  }
  if (const JsonValue* id = node.find("id"); id && id->isString()) {
    def.subtree_id = id->string;
  }
  if (const JsonValue* remap = node.find("remap"); remap && remap->isObject()) {
    parsePortMap(*remap, def.remap);
  }
  if (const JsonValue* children = node.find("children");
      children && children->isArray()) {
    for (const auto& child : children->array) {
      def.children.push_back(jsonToNodeDef(child));
    }
  }
  return def;
}

// Translates a boundary remap ("{key}" -> parent key, otherwise a literal) into
// the blackboard's scope bindings.
std::unordered_map<std::string, ScopeBinding> toScopeBindings(
    const PortsRemapping& remap) {
  std::unordered_map<std::string, ScopeBinding> bindings;
  for (const auto& [child_key, value] : remap) {
    ScopeBinding binding;
    if (TreeNode::isBlackboardPointer(value)) {
      binding.kind = ScopeBinding::Kind::ParentKey;
      binding.value = TreeNode::stripBlackboardPointer(value);
    } else {
      binding.kind = ScopeBinding::Kind::Literal;
      binding.value = value;
    }
    bindings[child_key] = binding;
  }
  return bindings;
}
}  // namespace

ActionTreeFactory::ActionTreeFactory() {
  // Control nodes
  registerBuilder("Sequence", makeBuilder<SequenceNode>());
  registerBuilder("SequenceWithMemory", makeBuilder<SequenceWithMemoryNode>());
  registerBuilder("Fallback", makeBuilder<FallbackNode>());
  registerBuilder("ReactiveSequence", makeBuilder<ReactiveSequenceNode>());
  registerBuilder("ReactiveFallback", makeBuilder<ReactiveFallbackNode>());
  registerBuilder("Parallel", makeBuilder<ParallelNode>());

  // Decorator nodes
  registerBuilder("Inverter", makeBuilder<InverterNode>());
  registerBuilder("ForceSuccess", makeBuilder<ForceSuccessNode>());
  registerBuilder("ForceFailure", makeBuilder<ForceFailureNode>());
  registerBuilder("KeepRunningUntilFailure",
                  makeBuilder<KeepRunningUntilFailureNode>());
  registerBuilder("Repeat", makeBuilder<RepeatNode>());
  registerBuilder("RetryUntilSuccessful", makeBuilder<RetryNode>());
  registerBuilder("Timeout", makeBuilder<TimeoutNode>());
}

void ActionTreeFactory::registerBuilder(const std::string& id,
                                        Builder builder) {
  if (builders_.count(id) != 0) {
    throw LogicError("node type already registered: [" + id + "]");
  }
  builders_[id] = std::move(builder);
}

TreeNode* ActionTreeFactory::buildRecursive(const NodeDef& def, Tree& tree,
                                            const Blackboard::Ptr& blackboard,
                                            BuildContext ctx) {
  if (ctx.depth > kMaxTreeDepth) {
    throw RuntimeError("tree exceeds the maximum depth of " +
                       std::to_string(kMaxTreeDepth));
  }

  // A SubTree expands a named tree into a fresh child scope and acts as a
  // transparent passthrough over the expanded body.
  if (def.type == "SubTree") {
    if (def.subtree_id.empty()) {
      throw RuntimeError("SubTree requires a non-empty \"id\"");
    }
    if (!def.children.empty()) {
      throw LogicError("SubTree [" + def.subtree_id +
                       "] must not declare children");
    }
    auto tree_it = ctx.trees.find(def.subtree_id);
    if (tree_it == ctx.trees.end()) {
      throw RuntimeError("SubTree references unknown tree [" + def.subtree_id +
                         "]");
    }
    if (ctx.active_subtrees.count(def.subtree_id) != 0) {
      throw RuntimeError("SubTree cycle detected at [" + def.subtree_id + "]");
    }

    Blackboard::Ptr child_bb =
        Blackboard::createChild(blackboard, toScopeBindings(def.remap));

    NodeConfig config;
    config.blackboard =
        blackboard;  // the SubTree node lives in the parent scope
    std::string instance_name = def.name.empty() ? def.subtree_id : def.name;
    auto node = std::make_unique<SubTreeNode>(instance_name, config);
    node->setRegistrationId("SubTree");
    auto* sub = static_cast<SubTreeNode*>(tree.own(std::move(node)));

    ctx.active_subtrees.insert(def.subtree_id);
    BuildContext body_ctx{ctx.trees, ctx.active_subtrees, ctx.depth + 1};
    sub->setChild(buildRecursive(tree_it->second, tree, child_bb, body_ctx));
    ctx.active_subtrees.erase(def.subtree_id);
    return sub;
  }

  auto it = builders_.find(def.type);
  if (it == builders_.end()) {
    throw RuntimeError("no node type registered with ID [" + def.type + "]");
  }

  NodeConfig config;
  config.blackboard = blackboard;
  config.ports = def.ports;

  std::string instance_name = def.name.empty() ? def.type : def.name;
  std::unique_ptr<TreeNode> node = it->second(instance_name, config);
  node->setRegistrationId(def.type);

  TreeNode* raw = tree.own(std::move(node));

  BuildContext child_ctx{ctx.trees, ctx.active_subtrees, ctx.depth + 1};
  switch (raw->category()) {
    case NodeCategory::Leaf:
      if (!def.children.empty()) {
        throw LogicError("leaf node [" + def.type + "] must have no children");
      }
      break;
    case NodeCategory::Decorator: {
      if (def.children.size() != 1) {
        throw LogicError("decorator [" + def.type +
                         "] must have exactly 1 child");
      }
      auto* dec = static_cast<DecoratorNode*>(raw);
      dec->setChild(
          buildRecursive(def.children[0], tree, blackboard, child_ctx));
      break;
    }
    case NodeCategory::Control: {
      if (def.children.empty()) {
        throw LogicError("control node [" + def.type +
                         "] must have at least 1 child");
      }
      auto* ctrl = static_cast<ControlNode*>(raw);
      for (const auto& child : def.children) {
        ctrl->addChild(buildRecursive(child, tree, blackboard, child_ctx));
      }
      break;
    }
  }
  return raw;
}

Result<Tree> ActionTreeFactory::createTreeFromDefinition(
    const NodeDef& root, Blackboard::Ptr blackboard) {
  TreeSet set;
  set.root = root;
  return createTreeFromDefinition(set, std::move(blackboard));
}

Result<Tree> ActionTreeFactory::createTreeFromDefinition(
    const TreeSet& trees, Blackboard::Ptr blackboard) {
  if (!blackboard) {
    blackboard = Blackboard::create();
  }
  Tree tree;
  tree.setBlackboard(blackboard);
  // buildRecursive throws on invalid input; caught here so the public API is
  // return-based (see docs/cpp-coding-guidelines.md).
  try {
    std::set<std::string> active_subtrees;
    BuildContext ctx{trees.trees, active_subtrees, 0};
    TreeNode* root_node = buildRecursive(trees.root, tree, blackboard, ctx);
    tree.setRoot(root_node);
  } catch (const std::exception& e) {
    return Result<Tree>::failure(e.what());
  }
  return Result<Tree>(std::move(tree));
}

Result<TreeSet> ActionTreeFactory::parseDefinitionFromJson(
    const std::string& json_text) {
  Result<JsonValue> doc = parseJson(json_text);
  if (!doc) {
    return Result<TreeSet>::failure(doc.error());
  }
  try {
    TreeSet set;
    const JsonValue& document = doc.value();
    const JsonValue* trees = document.find("trees");
    if (trees && trees->isObject()) {
      for (const auto& [name, node] : trees->object) {
        set.trees[name] = jsonToNodeDef(node);
      }
      const JsonValue* root = document.find("root");
      if (!root || !root->isString()) {
        throw RuntimeError(
            "with \"trees\", \"root\" must be a string naming a tree");
      }
      auto it = set.trees.find(root->string);
      if (it == set.trees.end()) {
        throw RuntimeError("root names an unknown tree [" + root->string + "]");
      }
      set.root = it->second;
    } else {
      const JsonValue* root = document.find("root");
      set.root = jsonToNodeDef(root ? *root : document);
    }
    return set;
  } catch (const std::exception& e) {
    return Result<TreeSet>::failure(e.what());
  }
}

Result<Tree> ActionTreeFactory::createTreeFromJson(const std::string& json_text,
                                                   Blackboard::Ptr blackboard) {
  Result<TreeSet> def = parseDefinitionFromJson(json_text);
  if (!def) {
    return Result<Tree>::failure(def.error());
  }
  return createTreeFromDefinition(def.value(), std::move(blackboard));
}

}  // namespace actree

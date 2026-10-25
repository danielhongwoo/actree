#include "actree/factory.h"

#include <string>

#include "actree/control_nodes.h"
#include "actree/decorator_nodes.h"
#include "yyjson.h"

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

std::string jsonScalarToString(yyjson_val* v) {
  if (yyjson_is_str(v)) {
    return yyjson_get_str(v);
  }
  if (yyjson_is_bool(v)) {
    return yyjson_get_bool(v) ? "true" : "false";
  }
  // yyjson_is_int is true for both sint and uint; check the specific subtypes
  // so a value above INT64_MAX is not rendered through the signed accessor.
  if (yyjson_is_uint(v)) {
    return std::to_string(yyjson_get_uint(v));
  }
  if (yyjson_is_sint(v)) {
    return std::to_string(yyjson_get_sint(v));
  }
  if (yyjson_is_real(v)) {
    return std::to_string(yyjson_get_real(v));
  }
  throw RuntimeError("port value must be a string, number or bool");
}

void parsePortMap(yyjson_val* obj, PortsRemapping& out) {
  size_t idx = 0;
  size_t max = 0;
  yyjson_val* key = nullptr;
  yyjson_val* value = nullptr;
  yyjson_obj_foreach(obj, idx, max, key, value) {
    out[yyjson_get_str(key)] = jsonScalarToString(value);
  }
}

NodeDef jsonToNodeDef(yyjson_val* node) {
  if (!yyjson_is_obj(node)) {
    throw RuntimeError("a tree node must be a JSON object");
  }
  NodeDef def;
  yyjson_val* type = yyjson_obj_get(node, "type");
  if (!yyjson_is_str(type)) {
    throw RuntimeError("a tree node requires a string field \"type\"");
  }
  def.type = yyjson_get_str(type);

  if (yyjson_val* name = yyjson_obj_get(node, "name"); yyjson_is_str(name)) {
    def.name = yyjson_get_str(name);
  }
  if (yyjson_val* ports = yyjson_obj_get(node, "ports"); yyjson_is_obj(ports)) {
    parsePortMap(ports, def.ports);
  }
  if (yyjson_val* id = yyjson_obj_get(node, "id"); yyjson_is_str(id)) {
    def.subtree_id = yyjson_get_str(id);
  }
  if (yyjson_val* remap = yyjson_obj_get(node, "remap"); yyjson_is_obj(remap)) {
    parsePortMap(remap, def.remap);
  }
  if (yyjson_val* children = yyjson_obj_get(node, "children");
      yyjson_is_arr(children)) {
    size_t idx = 0;
    size_t max = 0;
    yyjson_val* child = nullptr;
    yyjson_arr_foreach(children, idx, max, child) {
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
  registerBuilder("ParallelAll", makeBuilder<ParallelAllNode>());
  registerBuilder("IfThenElse", makeBuilder<IfThenElseNode>());
  registerBuilder("WhileDoElse", makeBuilder<WhileDoElseNode>());
  registerBuilder("Switch", makeBuilder<SwitchNode>());
  registerBuilder("TryCatch", makeBuilder<TryCatchNode>());

  // Decorator nodes
  registerBuilder("Inverter", makeBuilder<InverterNode>());
  registerBuilder("ForceSuccess", makeBuilder<ForceSuccessNode>());
  registerBuilder("ForceFailure", makeBuilder<ForceFailureNode>());
  registerBuilder("KeepRunningUntilFailure",
                  makeBuilder<KeepRunningUntilFailureNode>());
  registerBuilder("RunOnce", makeBuilder<RunOnceNode>());
  registerBuilder("Repeat", makeBuilder<RepeatNode>());
  registerBuilder("RetryUntilSuccessful", makeBuilder<RetryNode>());
  registerBuilder("Timeout", makeBuilder<TimeoutNode>());
  registerBuilder("Delay", makeBuilder<DelayNode>());

  // Action nodes
  registerBuilder("SetBlackboard", makeBuilder<SetBlackboardNode>());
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
      auto* ctrl = static_cast<ControlNode*>(raw);
      size_t n = def.children.size();
      if (n < ctrl->minChildren() || n > ctrl->maxChildren()) {
        throw LogicError("control node [" + def.type + "] has " +
                         std::to_string(n) +
                         " children, outside its allowed range");
      }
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
  // yyjson_read_opts takes a mutable buffer (it is not modified without the
  // in-situ flag, which we do not set). RAII guarantees the doc is freed.
  std::string buffer = json_text;
  yyjson_read_err err;
  std::unique_ptr<yyjson_doc, void (*)(yyjson_doc*)> doc(
      yyjson_read_opts(buffer.data(), buffer.size(), 0, nullptr, &err),
      &yyjson_doc_free);
  if (!doc) {
    return Result<TreeSet>::failure(
        "JSON parse error: " + std::string(err.msg) + " at byte " +
        std::to_string(err.pos));
  }

  try {
    TreeSet set;
    yyjson_val* document = yyjson_doc_get_root(doc.get());
    yyjson_val* trees = yyjson_obj_get(document, "trees");
    if (yyjson_is_obj(trees)) {
      size_t idx = 0;
      size_t max = 0;
      yyjson_val* name = nullptr;
      yyjson_val* node = nullptr;
      yyjson_obj_foreach(trees, idx, max, name, node) {
        set.trees[yyjson_get_str(name)] = jsonToNodeDef(node);
      }
      yyjson_val* root = yyjson_obj_get(document, "root");
      if (!yyjson_is_str(root)) {
        throw RuntimeError(
            R"(with "trees", "root" must be a string naming a tree)");
      }
      auto it = set.trees.find(yyjson_get_str(root));
      if (it == set.trees.end()) {
        throw RuntimeError("root names an unknown tree [" +
                           std::string(yyjson_get_str(root)) + "]");
      }
      set.root = it->second;
    } else {
      yyjson_val* root = yyjson_obj_get(document, "root");
      set.root = jsonToNodeDef(root ? root : document);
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

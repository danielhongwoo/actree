#include "actree/factory.h"

#include <cmath>

#include "actree/control_nodes.h"
#include "actree/decorator_nodes.h"
#include "actree/json.h"

namespace actree
{
namespace
{
template <typename T>
ActionTreeFactory::Builder makeBuilder()
{
  return [](const std::string& name, const NodeConfig& config) {
    return std::make_unique<T>(name, config);
  };
}

std::string jsonScalarToString(const JsonValue& v)
{
  switch (v.type)
  {
    case JsonValue::Type::String:
      return v.string;
    case JsonValue::Type::Bool:
      return v.boolean ? "true" : "false";
    case JsonValue::Type::Number:
    {
      double d = v.number;
      if (std::floor(d) == d && std::abs(d) < 1e15)
      {
        return std::to_string(static_cast<long long>(d));
      }
      return std::to_string(d);
    }
    default:
      throw RuntimeError("port value must be a string, number or bool");
  }
}

NodeDef jsonToNodeDef(const JsonValue& node)
{
  if (!node.isObject())
  {
    throw RuntimeError("a tree node must be a JSON object");
  }
  NodeDef def;
  const JsonValue* type = node.find("type");
  if (!type || !type->isString())
  {
    throw RuntimeError("a tree node requires a string field \"type\"");
  }
  def.type = type->string;

  if (const JsonValue* name = node.find("name"); name && name->isString())
  {
    def.name = name->string;
  }

  if (const JsonValue* ports = node.find("ports"); ports && ports->isObject())
  {
    for (const auto& [key, value] : ports->object)
    {
      def.ports[key] = jsonScalarToString(value);
    }
  }

  if (const JsonValue* children = node.find("children"); children && children->isArray())
  {
    for (const auto& child : children->array)
    {
      def.children.push_back(jsonToNodeDef(child));
    }
  }
  return def;
}
}   // namespace

ActionTreeFactory::ActionTreeFactory()
{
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
  registerBuilder("KeepRunningUntilFailure", makeBuilder<KeepRunningUntilFailureNode>());
  registerBuilder("Repeat", makeBuilder<RepeatNode>());
  registerBuilder("RetryUntilSuccessful", makeBuilder<RetryNode>());
  registerBuilder("Timeout", makeBuilder<TimeoutNode>());
}

void ActionTreeFactory::registerBuilder(const std::string& id, Builder builder)
{
  if (builders_.count(id) != 0)
  {
    throw LogicError("node type already registered: [" + id + "]");
  }
  builders_[id] = std::move(builder);
}

TreeNode* ActionTreeFactory::buildRecursive(const NodeDef& def, Tree& tree,
                                              const Blackboard::Ptr& blackboard)
{
  auto it = builders_.find(def.type);
  if (it == builders_.end())
  {
    throw RuntimeError("no node type registered with ID [" + def.type + "]");
  }

  NodeConfig config;
  config.blackboard = blackboard;
  config.ports = def.ports;

  std::string instance_name = def.name.empty() ? def.type : def.name;
  std::unique_ptr<TreeNode> node = it->second(instance_name, config);
  node->setRegistrationId(def.type);

  TreeNode* raw = tree.own(std::move(node));

  switch (raw->category())
  {
    case NodeCategory::Leaf:
      if (!def.children.empty())
      {
        throw LogicError("leaf node [" + def.type + "] must have no children");
      }
      break;
    case NodeCategory::Decorator:
    {
      if (def.children.size() != 1)
      {
        throw LogicError("decorator [" + def.type + "] must have exactly 1 child");
      }
      auto* dec = static_cast<DecoratorNode*>(raw);
      dec->setChild(buildRecursive(def.children[0], tree, blackboard));
      break;
    }
    case NodeCategory::Control:
    {
      if (def.children.empty())
      {
        throw LogicError("control node [" + def.type + "] must have at least 1 child");
      }
      auto* ctrl = static_cast<ControlNode*>(raw);
      for (const auto& child : def.children)
      {
        ctrl->addChild(buildRecursive(child, tree, blackboard));
      }
      break;
    }
  }
  return raw;
}

Result<Tree> ActionTreeFactory::createTreeFromDefinition(const NodeDef& root,
                                                          Blackboard::Ptr blackboard)
{
  if (!blackboard)
  {
    blackboard = Blackboard::create();
  }
  Tree tree;
  tree.setBlackboard(blackboard);
  // buildRecursive throws on invalid input; caught here so the public API is
  // return-based (see docs/coding-guidelines.md).
  try
  {
    TreeNode* root_node = buildRecursive(root, tree, blackboard);
    tree.setRoot(root_node);
  }
  catch (const std::exception& e)
  {
    return Result<Tree>::failure(e.what());
  }
  return Result<Tree>(std::move(tree));
}

Result<NodeDef> ActionTreeFactory::parseDefinitionFromJson(const std::string& json_text)
{
  Result<JsonValue> doc = parseJson(json_text);
  if (!doc)
  {
    return Result<NodeDef>::failure(doc.error());
  }
  const JsonValue* root = doc.value().find("root");
  const JsonValue& node = root ? *root : doc.value();
  try
  {
    return jsonToNodeDef(node);
  }
  catch (const std::exception& e)
  {
    return Result<NodeDef>::failure(e.what());
  }
}

Result<Tree> ActionTreeFactory::createTreeFromJson(const std::string& json_text,
                                                     Blackboard::Ptr blackboard)
{
  Result<NodeDef> def = parseDefinitionFromJson(json_text);
  if (!def)
  {
    return Result<Tree>::failure(def.error());
  }
  return createTreeFromDefinition(def.value(), std::move(blackboard));
}

}   // namespace actree

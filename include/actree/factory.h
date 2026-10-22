#pragma once

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "actree/blackboard.h"
#include "actree/leaf_nodes.h"
#include "actree/result.h"
#include "actree/tree.h"
#include "actree/tree_node.h"

namespace actree {
/// A parsed, format-independent description of a node (and its subtree).
struct NodeDef {
  std::string type;      // registration ID
  std::string name;      // optional instance name
  PortsRemapping ports;  // literal values or "{key}" blackboard refs
  std::vector<NodeDef> children;
};

/// Creates node instances from registration IDs and builds trees from NodeDefs.
class ActionTreeFactory {
 public:
  using Builder = std::function<std::unique_ptr<TreeNode>(
      const std::string& name, const NodeConfig& config)>;

  ActionTreeFactory();  // registers the built-in nodes

  /// Registers a custom node type constructible from (name, NodeConfig).
  template <typename T>
  void registerNodeType(const std::string& id) {
    registerBuilder(id, [](const std::string& name, const NodeConfig& config) {
      return std::make_unique<T>(name, config);
    });
  }

  void registerSimpleAction(const std::string& id,
                            SimpleActionNode::Functor fn) {
    registerBuilder(
        id, [fn](const std::string& name, const NodeConfig& config) {
          return std::make_unique<SimpleActionNode>(name, config, fn);
        });
  }

  void registerSimpleCondition(const std::string& id,
                               SimpleConditionNode::Functor fn) {
    registerBuilder(
        id, [fn](const std::string& name, const NodeConfig& config) {
          return std::make_unique<SimpleConditionNode>(name, config, fn);
        });
  }

  void registerBuilder(const std::string& id, Builder builder);

  bool isRegistered(const std::string& id) const {
    return builders_.count(id) != 0;
  }

  /// Builds a tree from an in-memory definition. Returns an error Result on an
  /// unknown node ID or invalid child count.
  Result<Tree> createTreeFromDefinition(const NodeDef& root,
                                        Blackboard::Ptr blackboard = nullptr);

  /// Parses JSON and builds a tree. See trees/sample.json for the schema.
  /// Returns an error Result on malformed JSON or an invalid tree.
  Result<Tree> createTreeFromJson(const std::string& json_text,
                                  Blackboard::Ptr blackboard = nullptr);

  /// Parses a tree definition from JSON text (without instantiating nodes).
  /// Returns an error Result on malformed JSON.
  static Result<NodeDef> parseDefinitionFromJson(const std::string& json_text);

 private:
  TreeNode* buildRecursive(const NodeDef& def, Tree& tree,
                           const Blackboard::Ptr& blackboard);

  std::unordered_map<std::string, Builder> builders_;
};

}  // namespace actree

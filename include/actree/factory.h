#pragma once

#include <functional>
#include <memory>
#include <set>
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
  std::string type;      // registration ID (or "SubTree")
  std::string name;      // optional instance name
  PortsRemapping ports;  // literal values or "{key}" blackboard refs
  std::vector<NodeDef> children;
  // SubTree only (type == "SubTree"):
  std::string subtree_id;  // name of the tree to expand
  PortsRemapping remap;  // boundary remapping: subtree key -> value or "{key}"
};

/// A parsed document: the entry tree plus the named-tree table that `SubTree`
/// references are expanded from. A single-tree document has an empty table.
struct TreeSet {
  NodeDef root;
  std::unordered_map<std::string, NodeDef> trees;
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
                            const SimpleActionNode::Functor& fn) {
    registerBuilder(
        id, [fn](const std::string& name, const NodeConfig& config) {
          return std::make_unique<SimpleActionNode>(name, config, fn);
        });
  }

  void registerSimpleCondition(const std::string& id,
                               const SimpleConditionNode::Functor& fn) {
    registerBuilder(
        id, [fn](const std::string& name, const NodeConfig& config) {
          return std::make_unique<SimpleConditionNode>(name, config, fn);
        });
  }

  void registerBuilder(const std::string& id, Builder builder);

  bool isRegistered(const std::string& id) const {
    return builders_.count(id) != 0;
  }

  /// Builds a single-tree definition (no named subtrees). Returns an error
  /// Result on an unknown node ID or invalid child count.
  Result<Tree> createTreeFromDefinition(const NodeDef& root,
                                        Blackboard::Ptr blackboard = nullptr);

  /// Builds a definition that may reference named subtrees. Returns an error
  /// Result on an unknown node ID, an unknown/cyclic subtree reference, an
  /// invalid child count, or exceeding the maximum tree depth.
  Result<Tree> createTreeFromDefinition(const TreeSet& trees,
                                        Blackboard::Ptr blackboard = nullptr);

  /// Parses JSON and builds a tree. See trees/sample.json for the schema.
  /// Returns an error Result on malformed JSON or an invalid tree.
  Result<Tree> createTreeFromJson(const std::string& json_text,
                                  Blackboard::Ptr blackboard = nullptr);

  /// Parses a tree definition (entry tree plus any named subtrees) from JSON
  /// text, without instantiating nodes. Returns an error Result on malformed
  /// JSON or a structurally invalid document.
  static Result<TreeSet> parseDefinitionFromJson(const std::string& json_text);

 private:
  // Expansion context threaded through the recursive build: the named-tree
  // table, the set of subtree names currently on the expansion path (cycle
  // detection), and the current depth (bounded by kMaxTreeDepth).
  struct BuildContext {
    // References by design: a short-lived context passed by value down the
    // synchronous recursion; both referents outlive it.
    // NOLINTBEGIN(cppcoreguidelines-avoid-const-or-ref-data-members)
    const std::unordered_map<std::string, NodeDef>& trees;
    std::set<std::string>& active_subtrees;
    // NOLINTEND(cppcoreguidelines-avoid-const-or-ref-data-members)
    int depth = 0;
  };

  TreeNode* buildRecursive(const NodeDef& def, Tree& tree,
                           const Blackboard::Ptr& blackboard, BuildContext ctx);

  std::unordered_map<std::string, Builder> builders_;
};

}  // namespace actree

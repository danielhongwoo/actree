#pragma once

#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include "actree/blackboard.h"
#include "actree/tree_node.h"

namespace actree
{
/// Owns all nodes of an instantiated behavior tree and drives ticking.
class Tree
{
public:
  Tree() = default;
  Tree(Tree&&) = default;
  Tree& operator=(Tree&&) = default;
  Tree(const Tree&) = delete;
  Tree& operator=(const Tree&) = delete;

  /// Ticks the root once and returns the resulting status.
  Status tickOnce()
  {
    if (!root_)
    {
      throw LogicError("Tree has no root");
    }
    return root_->executeTick();
  }

  /// Ticks repeatedly until the root stops returning Running, sleeping between
  /// ticks. Returns the final status.
  Status tickWhileRunning(std::chrono::milliseconds sleep = std::chrono::milliseconds(1))
  {
    Status status = tickOnce();
    while (status == Status::Running)
    {
      std::this_thread::sleep_for(sleep);
      status = tickOnce();
    }
    return status;
  }

  void halt()
  {
    if (root_)
    {
      root_->halt();
    }
  }

  TreeNode* root() const { return root_; }
  const Blackboard::Ptr& blackboard() const { return blackboard_; }
  const std::vector<std::unique_ptr<TreeNode>>& nodes() const { return nodes_; }

  // Used by the factory while building.
  TreeNode* own(std::unique_ptr<TreeNode> node)
  {
    TreeNode* raw = node.get();
    nodes_.push_back(std::move(node));
    return raw;
  }
  void setRoot(TreeNode* root) { root_ = root; }
  void setBlackboard(Blackboard::Ptr bb) { blackboard_ = std::move(bb); }

private:
  std::vector<std::unique_ptr<TreeNode>> nodes_;
  TreeNode* root_ = nullptr;
  Blackboard::Ptr blackboard_;
};

}   // namespace actree

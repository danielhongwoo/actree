#pragma once

#include <chrono>
#include <memory>
#include <thread>
#include <type_traits>
#include <vector>

#include "actree/blackboard.h"
#include "actree/tree_node.h"

namespace actree {
/// Owns all nodes of an instantiated behavior tree and drives ticking.
class Tree {
 public:
  Tree() = default;
  ~Tree() = default;
  Tree(Tree&&) = default;
  Tree& operator=(Tree&&) = default;
  Tree(const Tree&) = delete;
  Tree& operator=(const Tree&) = delete;

  /// Ticks the root once and returns the resulting status.
  Status tickOnce() {
    if (!root_) {
      throw LogicError("Tree has no root");
    }
    ++instr_->tick_index;
    return root_->executeTick();
  }

  /// Installs optional instrumentation (off by default). Set before ticking.
  void setObserver(TreeObserver* observer) { instr_->observer = observer; }
  void setPreTickHook(PreTickHook* hook) { instr_->pre_tick = hook; }

  /// Ticks repeatedly until the root stops returning Running, sleeping between
  /// ticks. Returns the final status.
  Status tickWhileRunning(
      std::chrono::milliseconds sleep = std::chrono::milliseconds(1)) {
    Status status = tickOnce();
    while (status == Status::Running) {
      std::this_thread::sleep_for(sleep);
      status = tickOnce();
    }
    return status;
  }

  void halt() {
    if (root_) {
      root_->halt();
    }
  }

  TreeNode* root() const { return root_; }
  const Blackboard::Ptr& blackboard() const { return blackboard_; }
  const std::vector<std::unique_ptr<TreeNode>>& nodes() const { return nodes_; }

  // Used by the factory while building.
  TreeNode* own(std::unique_ptr<TreeNode> node) {
    node->setInstrumentation(instr_.get());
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
  // Heap-held so its address stays stable when the Tree is moved (nodes keep a
  // raw pointer to it).
  std::unique_ptr<TreeInstrumentation> instr_ =
      std::make_unique<TreeInstrumentation>();
};

// Moving a Tree must not throw (nodes keep raw pointers into it; it is returned
// by move from the factory and stored in Result<Tree>).
static_assert(std::is_nothrow_move_constructible_v<Tree>);

}  // namespace actree

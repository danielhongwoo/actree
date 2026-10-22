#include "actree/tree_node.h"

#include <atomic>

namespace actree {
namespace {
std::atomic<uint16_t> g_uid_counter{1};
}

TreeNode::TreeNode(std::string name, NodeConfig config)
    : name_(std::move(name)),
      uid_(g_uid_counter++),
      config_(std::move(config)) {}

Status TreeNode::executeTick() {
  Status new_status = tick();
  if (new_status == Status::Idle) {
    throw LogicError("tick() of node [" + name_ + "] must not return Idle");
  }
  setStatus(new_status);
  return new_status;
}

void TreeNode::halt() { resetStatus(); }

}  // namespace actree

#include "actree/tree_node.h"

#include <atomic>
#include <optional>

namespace actree {
namespace {
std::atomic<uint16_t> g_uid_counter{1};
}

TreeNode::TreeNode(std::string name, NodeConfig config)
    : name_(std::move(name)),
      uid_(g_uid_counter++),
      config_(std::move(config)) {}

Status TreeNode::executeTick() {
  // A pre-tick hook may force a result in place of calling tick().
  std::optional<Status> forced;
  if (instr_ != nullptr && instr_->pre_tick != nullptr) {
    forced = instr_->pre_tick->onPreTick(*this, instr_->tick_index);
  }
  Status new_status = forced.has_value() ? *forced : tick();

  if (new_status == Status::Idle) {
    throw LogicError("tick() of node [" + name_ + "] must not return Idle");
  }
  if (forced.has_value() && new_status == Status::Running && !canBeRunning()) {
    throw LogicError("pre-tick hook forced Running on node [" + name_ +
                     "], which cannot be Running");
  }
  setStatus(new_status);  // records and notifies the observer on change
  return new_status;
}

void TreeNode::halt() { resetStatus(); }

}  // namespace actree

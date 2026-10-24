#pragma once

#include <chrono>

#include "actree/tree_node.h"

namespace actree {
/// Base class for nodes with exactly one child.
class DecoratorNode : public TreeNode {
 public:
  using TreeNode::TreeNode;

  NodeCategory category() const override { return NodeCategory::Decorator; }

  void setChild(TreeNode* child) { child_ = child; }
  TreeNode* child() const { return child_; }

  void halt() override {
    resetChild();
    resetStatus();
  }

 protected:
  TreeNode* child_ = nullptr;

  void resetChild() {
    if (child_ && child_->status() != Status::Idle) {
      child_->halt();
    }
  }
};

/// Expands and runs a named tree in a child scope (built by the factory). A
/// transparent passthrough: ticking it ticks the body and returns the body's
/// status unchanged; it holds no status of its own. halt() comes from the base.
class SubTreeNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

 protected:
  Status tick() override { return child_->executeTick(); }
};

/// Inverts Success <-> Failure. Running passes through.
class InverterNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

 protected:
  Status tick() override {
    Status child = child_->executeTick();
    switch (child) {
      case Status::Success:
        resetChild();
        return Status::Failure;
      case Status::Failure:
        resetChild();
        return Status::Success;
      case Status::Running:
        return Status::Running;
      case Status::Idle:
        throw LogicError("A child must never return Idle");
    }
    return Status::Idle;  // unreachable
  }
};

/// Always returns Success (unless the child is Running).
class ForceSuccessNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

 protected:
  Status tick() override {
    Status child = child_->executeTick();
    if (child == Status::Running) {
      return Status::Running;
    }
    resetChild();
    return Status::Success;
  }
};

/// Always returns Failure (unless the child is Running).
class ForceFailureNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

 protected:
  Status tick() override {
    Status child = child_->executeTick();
    if (child == Status::Running) {
      return Status::Running;
    }
    resetChild();
    return Status::Failure;
  }
};

/// Keeps ticking the child while it succeeds; returns Failure when it fails.
class KeepRunningUntilFailureNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

 protected:
  Status tick() override {
    Status child = child_->executeTick();
    if (child == Status::Failure) {
      resetChild();
      return Status::Failure;
    }
    if (child == Status::Success) {
      resetChild();
    }
    return Status::Running;
  }
};

/// Runs its child to completion once, then latches that terminal result and
/// replays it for the node's lifetime without ticking the child again. The
/// latch is the node's own recorded status: a terminal `status()` means the
/// child already completed, so the child is not ticked again. Unlike the other
/// decorators, `halt()` on a completed `RunOnce` is a no-op - the latched
/// terminal status is kept (not reset to `Idle`), so a reactive parent that
/// halts and re-selects it never re-runs the child. A `halt()` while the first
/// run is still in progress (child `Running`, nothing latched) resets to `Idle`
/// as usual, so a later entry starts the run over. (actree has no `SKIPPED`
/// status, so a completed `RunOnce` replays the child's actual result.)
class RunOnceNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

  void halt() override {
    if (status() == Status::Success || status() == Status::Failure) {
      return;  // completed: keep the latched terminal status
    }
    DecoratorNode::halt();  // in progress: normal halt (reset to Idle)
  }

 protected:
  Status tick() override {
    // status() here is the previously recorded status (executeTick records it
    // after tick). A terminal value means the child already completed once:
    // replay it without ticking the child again. Otherwise run the child.
    if (status() == Status::Success || status() == Status::Failure) {
      return status();
    }
    return child_->executeTick();
  }
};

/// Repeats the child until it succeeds `num_cycles` times. If the child fails,
/// returns Failure immediately. num_cycles == -1 means forever.
/// Reads the count from port "num_cycles" when present.
class RepeatNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

  void halt() override {
    repeat_count_ = 0;
    DecoratorNode::halt();
  }

 protected:
  Status tick() override {
    if (auto v = getInput<int>("num_cycles")) {
      num_cycles_ = *v;
    }
    while (repeat_count_ < num_cycles_ || num_cycles_ == -1) {
      Status child = child_->executeTick();
      if (child == Status::Running) {
        return Status::Running;
      }
      if (child == Status::Failure) {
        repeat_count_ = 0;
        resetChild();
        return Status::Failure;
      }
      // Success
      ++repeat_count_;
      resetChild();
    }
    repeat_count_ = 0;
    return Status::Success;
  }

 private:
  int num_cycles_ = 1;
  int repeat_count_ = 0;
};

/// Retries the child on failure up to `num_attempts` times. num_attempts == -1
/// means forever. Reads the count from port "num_attempts" when present.
class RetryNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

  void halt() override {
    try_count_ = 0;
    DecoratorNode::halt();
  }

 protected:
  Status tick() override {
    if (auto v = getInput<int>("num_attempts")) {
      max_attempts_ = *v;
    }
    while (try_count_ < max_attempts_ || max_attempts_ == -1) {
      Status child = child_->executeTick();
      if (child == Status::Running) {
        return Status::Running;
      }
      if (child == Status::Success) {
        try_count_ = 0;
        resetChild();
        return Status::Success;
      }
      // Failure
      ++try_count_;
      resetChild();
    }
    try_count_ = 0;
    return Status::Failure;
  }

 private:
  int max_attempts_ = 1;
  int try_count_ = 0;
};

/// Fails (and halts the child) if the child does not complete within `msec`.
/// Reads the timeout from port "msec" when present.
class TimeoutNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

  void halt() override {
    started_ = false;
    DecoratorNode::halt();
  }

 protected:
  Status tick() override {
    if (auto v = getInput<int>("msec")) {
      msec_ = *v;
    }
    const auto now = std::chrono::steady_clock::now();
    if (!started_) {
      started_ = true;
      deadline_ = now + std::chrono::milliseconds(msec_);
    }
    if (now >= deadline_) {
      resetChild();
      started_ = false;
      return Status::Failure;
    }
    Status child = child_->executeTick();
    if (child != Status::Running) {
      started_ = false;
    }
    return child;
  }

 private:
  int msec_ = 0;
  bool started_ = false;
  std::chrono::steady_clock::time_point deadline_{};
};

/// Defers its child: on entry, waits `delay_msec` of real time returning
/// `Running` without ticking the child; once elapsed, ticks the child every
/// tick and returns its status (the delay is not re-applied while it runs). On
/// the child's terminal status it returns to Idle, so a later entry waits again.
/// Reads the delay once at entry from port "delay_msec" (default 0 = no wait);
/// an absent, unresolved or non-integer value reads as the default.
class DelayNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

  void halt() override {
    started_ = false;
    DecoratorNode::halt();
  }

 protected:
  Status tick() override {
    const auto now = std::chrono::steady_clock::now();
    if (!started_) {
      started_ = true;
      // Latch the delay at entry (unlike TimeoutNode, which re-reads every
      // tick). An absent/unresolved/non-integer port reads as the default 0, so
      // reset to it rather than keeping a previous value.
      const int delay_msec = getInput<int>("delay_msec").value_or(0);
      deadline_ = now + std::chrono::milliseconds(delay_msec);
    }
    if (now < deadline_) {
      return Status::Running;  // still waiting; do not tick the child
    }
    Status child = child_->executeTick();
    if (child != Status::Running) {
      started_ = false;  // terminal -> back to Idle; a later entry re-waits
    }
    return child;
  }

 private:
  bool started_ = false;
  std::chrono::steady_clock::time_point deadline_{};
};

}  // namespace actree

#pragma once

#include <chrono>
#include <cstddef>

#include "actree/tree_node.h"

namespace actree {
/// Base class for nodes with exactly one child.
class DecoratorNode : public TreeNode {
 public:
  using TreeNode::TreeNode;

  NodeCategory category() const override { return NodeCategory::Decorator; }

  void setChild(TreeNode* child) { child_ = child; }
  TreeNode* child() const { return child_; }

  size_t childCount() const noexcept override { return child_ ? 1 : 0; }
  const TreeNode* child(size_t i) const noexcept override {
    return (i == 0) ? child_ : nullptr;
  }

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

/// Shared "run" bookkeeping for the time-based decorators (core spec "Built-in
/// node return rules", Timeout / Delay). A run starts on a real tick while no
/// run is in progress: the limit is read once from `port` as int milliseconds
/// (absent, non-integer, negative, or out of range reads as 0) and the tick
/// time is taken as the start. A run ends on a terminal result or halt(). A
/// result forced by the pre-tick hook bypasses tick(), so it neither starts nor
/// ends a run.
class TimedDecoratorNode : public DecoratorNode {
 public:
  using DecoratorNode::DecoratorNode;

  void halt() override {
    in_run_ = false;
    DecoratorNode::halt();
  }

 protected:
  // Starts a run if none is in progress (call first in tick()).
  void enterRun(const char* port) {
    if (in_run_) {
      return;
    }
    in_run_ = true;
    const int msec = getInput<int>(port).value_or(0);
    limit_ = std::chrono::milliseconds(msec > 0 ? msec : 0);
    start_ = tickTime();
  }

  void endRun() { in_run_ = false; }

  bool limitReached() const { return tickTime() - start_ >= limit_; }

  // Ends the run when the child's result is terminal; returns the result.
  Status relay(Status child) {
    if (child != Status::Running) {
      endRun();
    }
    return child;
  }

 private:
  bool in_run_ = false;
  std::chrono::nanoseconds start_{0};
  std::chrono::nanoseconds limit_{0};
};

/// Bounds how long its child may run: on every tick of a run, once the elapsed
/// tick time reaches `msec`, halts the child and fails without ticking it.
/// msec 0 (the default) fails on the entry tick.
class TimeoutNode : public TimedDecoratorNode {
 public:
  using TimedDecoratorNode::TimedDecoratorNode;

 protected:
  Status tick() override {
    enterRun("msec");
    if (limitReached()) {
      if (child_->status() == Status::Running) {
        child_->halt();
      }
      endRun();
      return Status::Failure;
    }
    return relay(child_->executeTick());
  }
};

/// Defers its child: returns Running without ticking it until the elapsed tick
/// time reaches `delay_msec`, then ticks it every tick and returns its status
/// (the delay is not re-applied within the run). Each new run waits again.
class DelayNode : public TimedDecoratorNode {
 public:
  using TimedDecoratorNode::TimedDecoratorNode;

  void halt() override {
    waited_ = false;
    TimedDecoratorNode::halt();
  }

 protected:
  Status tick() override {
    enterRun("delay_msec");
    if (!waited_) {
      if (!limitReached()) {
        return Status::Running;  // still waiting; do not tick the child
      }
      waited_ = true;
    }
    const Status child = relay(child_->executeTick());
    if (child != Status::Running) {
      waited_ = false;
    }
    return child;
  }

 private:
  bool waited_ = false;
};

}  // namespace actree

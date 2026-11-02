#pragma once

#include <algorithm>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

#include "actree/tree_node.h"

namespace actree {
/// Base class for nodes with 1..N children. Children are owned by the Tree;
/// the control node keeps non-owning pointers.
class ControlNode : public TreeNode {
 public:
  using TreeNode::TreeNode;

  NodeCategory category() const override { return NodeCategory::Control; }

  // Virtual so a node that keeps per-child state can size it here, at build
  // time, instead of on the tick path.
  virtual void addChild(TreeNode* child) { children_.push_back(child); }
  size_t childrenCount() const { return children_.size(); }
  const std::vector<TreeNode*>& children() const { return children_; }

  size_t childCount() const noexcept override { return children_.size(); }
  const TreeNode* child(size_t i) const noexcept override {
    return i < children_.size() ? children_[i] : nullptr;
  }

  // Allowed child-count range, validated at tree build. The generic Control
  // rule is ">= 1"; nodes with a stricter shape (IfThenElse, WhileDoElse,
  // Switch) override these.
  virtual size_t minChildren() const { return 1; }
  virtual size_t maxChildren() const {
    return std::numeric_limits<size_t>::max();
  }

  void halt() override {
    resetChildren();
    resetStatus();
  }

 protected:
  std::vector<TreeNode*> children_;

  void haltChild(size_t i) {
    if (children_[i]->status() != Status::Idle) {
      children_[i]->halt();
    }
  }

  void resetChildren() {
    for (size_t i = 0; i < children_.size(); ++i) {
      haltChild(i);
    }
  }
};

//---------------------------------------------------------------------
/// Ticks children in order. Fails as soon as one fails (resetting progress).
/// Succeeds when all succeed. Remembers the running child across ticks.
class SequenceNode : public ControlNode {
 public:
  using ControlNode::ControlNode;

  void halt() override {
    current_ = 0;
    ControlNode::halt();
  }

 protected:
  Status tick() override {
    while (current_ < children_.size()) {
      Status child = children_[current_]->executeTick();
      if (child == Status::Running) {
        return Status::Running;
      }
      if (child == Status::Failure) {
        resetChildren();
        current_ = 0;
        return Status::Failure;
      }
      ++current_;  // Success
    }
    resetChildren();
    current_ = 0;
    return Status::Success;
  }

 private:
  size_t current_ = 0;
};

/// Like SequenceNode, but on failure it does NOT reset progress: the next
/// tick resumes from the failed child (= BT.CPP SequenceStar).
class SequenceWithMemoryNode : public ControlNode {
 public:
  using ControlNode::ControlNode;

  void halt() override {
    current_ = 0;
    ControlNode::halt();
  }

 protected:
  Status tick() override {
    while (current_ < children_.size()) {
      Status child = children_[current_]->executeTick();
      if (child == Status::Running) {
        return Status::Running;
      }
      if (child == Status::Failure) {
        // Keep current_ so we retry from here; reset from here onward.
        for (size_t i = current_; i < children_.size(); ++i) {
          haltChild(i);
        }
        return Status::Failure;
      }
      ++current_;  // Success
    }
    resetChildren();
    current_ = 0;
    return Status::Success;
  }

 private:
  size_t current_ = 0;
};

/// Ticks children in order. Succeeds as soon as one succeeds. Fails when all
/// fail. Remembers the running child across ticks.
class FallbackNode : public ControlNode {
 public:
  using ControlNode::ControlNode;

  void halt() override {
    current_ = 0;
    ControlNode::halt();
  }

 protected:
  Status tick() override {
    while (current_ < children_.size()) {
      Status child = children_[current_]->executeTick();
      if (child == Status::Running) {
        return Status::Running;
      }
      if (child == Status::Success) {
        resetChildren();
        current_ = 0;
        return Status::Success;
      }
      ++current_;  // Failure
    }
    resetChildren();
    current_ = 0;
    return Status::Failure;
  }

 private:
  size_t current_ = 0;
};

/// Re-evaluates all children from the start on every tick. A running child
/// halts the others. Fails if any fails; succeeds when all succeed.
class ReactiveSequenceNode : public ControlNode {
 protected:
  Status tick() override {
    size_t success_count = 0;
    for (size_t index = 0; index < children_.size(); ++index) {
      Status child = children_[index]->executeTick();
      switch (child) {
        case Status::Running:
          for (size_t i = 0; i < children_.size(); ++i) {
            if (i != index) {
              haltChild(i);
            }
          }
          return Status::Running;
        case Status::Failure:
          resetChildren();
          return Status::Failure;
        case Status::Success:
          ++success_count;
          break;
        case Status::Idle:
          throw LogicError("A child must never return Idle");
      }
    }
    resetChildren();
    return (success_count == children_.size()) ? Status::Success
                                               : Status::Running;
  }

 public:
  using ControlNode::ControlNode;
};

/// Reactive counterpart of Fallback: succeeds if any child succeeds, fails
/// only if all fail, re-evaluating from the start each tick.
class ReactiveFallbackNode : public ControlNode {
 protected:
  Status tick() override {
    size_t failure_count = 0;
    for (size_t index = 0; index < children_.size(); ++index) {
      Status child = children_[index]->executeTick();
      switch (child) {
        case Status::Running:
          for (size_t i = 0; i < children_.size(); ++i) {
            if (i != index) {
              haltChild(i);
            }
          }
          return Status::Running;
        case Status::Success:
          resetChildren();
          return Status::Success;
        case Status::Failure:
          ++failure_count;
          break;
        case Status::Idle:
          throw LogicError("A child must never return Idle");
      }
    }
    resetChildren();
    return (failure_count == children_.size()) ? Status::Failure
                                               : Status::Running;
  }

 public:
  using ControlNode::ControlNode;
};

/// Ticks all children "in parallel" (logically, within one tick). Succeeds
/// when `success_count` children succeed, fails when it can no longer reach
/// that threshold or `failure_count` children fail.
///
/// Thresholds come from ports "success_count" / "failure_count" when present.
/// Negative values count relative to the number of children (-1 == all).
class ParallelNode : public ControlNode {
 public:
  using ControlNode::ControlNode;

  void addChild(TreeNode* child) override {
    // Grow the flags first: if the second push throws, the extra flag is
    // harmless (only indices below children_.size() are read).
    completed_.push_back(false);
    ControlNode::addChild(child);
  }

  void halt() override {
    clearCompleted();
    ControlNode::halt();
  }

 protected:
  Status tick() override {
    if (auto v = getInput<int>("success_count")) {
      success_threshold_ = *v;
    }
    if (auto v = getInput<int>("failure_count")) {
      failure_threshold_ = *v;
    }

    const size_t count = children_.size();
    checkCompletedSize();
    const size_t success_th = resolveThreshold(success_threshold_);
    const size_t failure_th = resolveThreshold(failure_threshold_);

    if (count < success_th) {
      throw LogicError("Parallel: fewer children than success threshold");
    }

    size_t success_num = 0;
    size_t failure_num = 0;

    for (size_t i = 0; i < count; ++i) {
      const bool already_done = completed_[i];
      Status child =
          already_done ? children_[i]->status() : children_[i]->executeTick();

      switch (child) {
        case Status::Success:
          completed_[i] = true;
          if (++success_num >= success_th) {
            clearCompleted();
            resetChildren();
            return Status::Success;
          }
          break;
        case Status::Failure:
          completed_[i] = true;
          ++failure_num;
          if (failure_num >= failure_th || failure_num > count - success_th) {
            clearCompleted();
            resetChildren();
            return Status::Failure;
          }
          break;
        case Status::Running:
          break;
        case Status::Idle:
          throw LogicError("A child must never return Idle");
      }
    }
    return Status::Running;
  }

 private:
  size_t resolveThreshold(int threshold) const {
    if (threshold < 0) {
      long v = static_cast<long>(children_.size()) + threshold + 1;
      return v > 0 ? static_cast<size_t>(v) : 0;
    }
    return static_cast<size_t>(threshold);
  }

  // children_ is protected, so a subclass could add a child without
  // addChild(); fail fast instead of reading past the flags.
  void checkCompletedSize() const {
    if (completed_.size() != children_.size()) {
      throw LogicError("Parallel: children must be added with addChild()");
    }
  }

  void clearCompleted() {
    std::fill(completed_.begin(), completed_.end(), false);
  }

  int success_threshold_ = -1;  // default: all children
  int failure_threshold_ = 1;   // default: any one failure
  // Per-child "finished this round" flags, sized once in addChild() so the tick
  // path never allocates. A child's own status() cannot stand in for this: a
  // node may keep a terminal status across halt (RunOnce), yet it must still be
  // ticked once in the next round.
  std::vector<bool> completed_;
};

//---------------------------------------------------------------------
/// Ticks all children to completion without halting any early. Each tick it
/// ticks every not-yet-completed child once (a completed child's terminal
/// result is remembered, not re-ticked) and returns Running until every child
/// is terminal - even once enough have failed to meet the threshold. On the
/// tick the last child finishes, it resets all children and returns Failure if
/// the number of failed children reaches the failure threshold, otherwise
/// Success. A more predictable sibling of Parallel: every child runs exactly
/// once per round, and a child is stopped early only by halt(), never by a
/// verdict.
///
/// The threshold comes from port "failure_count" (default 1; an absent,
/// unresolved, or non-integer value is read as the default). A negative value
/// is relative to the child count (-1 == all must fail). The resolved threshold
/// is clamped to [1, child count] so both outcomes stay reachable.
class ParallelAllNode : public ControlNode {
 public:
  using ControlNode::ControlNode;

  void addChild(TreeNode* child) override {
    // Grow the flags first: if the second push throws, the extra flag is
    // harmless (only indices below children_.size() are read).
    completed_.push_back(false);
    ControlNode::addChild(child);
  }

  void halt() override {
    clearCompleted();
    ControlNode::halt();
  }

 protected:
  Status tick() override {
    const size_t count = children_.size();
    checkCompletedSize();
    size_t failure_num = 0;
    size_t done_num = 0;

    for (size_t i = 0; i < count; ++i) {
      const bool already_done = completed_[i];
      const Status child =
          already_done ? children_[i]->status() : children_[i]->executeTick();

      switch (child) {
        case Status::Success:
          completed_[i] = true;
          ++done_num;
          break;
        case Status::Failure:
          completed_[i] = true;
          ++done_num;
          ++failure_num;
          break;
        case Status::Running:
          break;
        case Status::Idle:
          // unreachable: executeTick() rejects an Idle result upstream, and a
          // remembered (already-done) child is terminal by construction.
          throw LogicError("A child must never return Idle");
      }
    }

    if (done_num < count) {
      return Status::Running;
    }

    const size_t failure_th =
        resolveFailureThreshold(getInput<int>("failure_count").value_or(1));
    clearCompleted();
    resetChildren();
    return (failure_num >= failure_th) ? Status::Failure : Status::Success;
  }

 private:
  // Resolve a failure_count value to an absolute threshold: a negative value is
  // relative to the child count (child count + value + 1), then clamp to
  // [1, child count] so a verdict always keeps both outcomes reachable.
  size_t resolveFailureThreshold(int failure_count) const {
    const auto count = static_cast<long>(children_.size());
    long th = failure_count;
    if (th < 0) {
      th = count + th + 1;  // relative to child count; -1 == all
    }
    th = std::max(th, 1L);     // clamp low: at least one failure fails
    th = std::min(th, count);  // clamp high: at most all children
    return static_cast<size_t>(th);
  }

  // children_ is protected, so a subclass could add a child without
  // addChild(); fail fast instead of reading past the flags.
  void checkCompletedSize() const {
    if (completed_.size() != children_.size()) {
      throw LogicError("ParallelAll: children must be added with addChild()");
    }
  }

  void clearCompleted() {
    std::fill(completed_.begin(), completed_.end(), false);
  }

  // Per-child "finished this round" flags, sized once in addChild() (see
  // ParallelNode for why a child's status() cannot replace them).
  std::vector<bool> completed_;
};

//---------------------------------------------------------------------
/// 2 or 3 children: condition, then, optional else. Ticks the condition first;
/// on Success runs "then", on Failure runs "else" (or returns Failure when
/// there is no else). The chosen branch is latched until it finishes. Not
/// reactive.
class IfThenElseNode : public ControlNode {
 public:
  using ControlNode::ControlNode;

  size_t minChildren() const override { return 2; }
  size_t maxChildren() const override { return 3; }

  void halt() override {
    branch_ = 0;
    ControlNode::halt();
  }

 protected:
  Status tick() override {
    if (branch_ == 0) {
      Status cond = children_[0]->executeTick();
      if (cond == Status::Running) {
        return Status::Running;
      }
      if (cond == Status::Success) {
        branch_ = 1;  // then
      } else if (children_.size() == 3) {
        branch_ = 2;  // else
      } else {
        reset();  // no else: reset the condition and re-evaluate next tick
        return Status::Failure;
      }
    }

    Status result = children_[branch_]->executeTick();
    if (result != Status::Running) {
      reset();  // re-evaluate the condition from Idle next tick
    }
    return result;
  }

 private:
  // Return to the condition-evaluating state, resetting the condition and the
  // chosen branch to Idle so the next tick re-evaluates child 0 from Idle.
  void reset() {
    resetChildren();
    branch_ = 0;
  }

  size_t branch_ = 0;  // 0 = evaluate condition, 1 = then, 2 = else
};

//---------------------------------------------------------------------
/// Reactive counterpart of IfThenElse (2 or 3 children). Child 0 is the
/// condition (any node), child 1 the `do` branch, child 2 the optional `else`
/// branch. Unlike IfThenElse the condition is not latched: it is re-evaluated
/// every tick, ticked first even while a branch is Running. While the condition
/// is Running the node returns Running. Otherwise condition Success selects
/// `do` and Failure selects `else` (or no branch when there is no `else`); a
/// branch other than the selected one that a previous tick left Running is
/// halted, so flipping the condition stops the previously running branch. The
/// selected branch is then ticked and its status returned; on a terminal status
/// (or Failure with no `else`) all children (the condition included) are
/// reset to Idle so the next tick re-evaluates the condition from Idle. Holds
/// no latch state, so the base ControlNode::halt() (halt running children,
/// reset to Idle) is sufficient.
class WhileDoElseNode : public ControlNode {
 public:
  using ControlNode::ControlNode;

  size_t minChildren() const override { return 2; }
  size_t maxChildren() const override { return 3; }

 protected:
  Status tick() override {
    Status cond = children_[0]->executeTick();
    if (cond == Status::Running) {
      return Status::Running;  // condition still deciding; defer
    }
    if (cond == Status::Failure && children_.size() < 3) {
      resetChildren();  // no else: stop a running `do`, reset the condition
      return Status::Failure;
    }

    const size_t selected = (cond == Status::Success) ? 1 : 2;  // do : else
    const size_t other = (selected == 1) ? 2 : 1;
    // Reactive: a branch left Running that is not the one now selected is
    // halted before the selected branch runs (index 2 guarded: 2-child form).
    if (other < children_.size()) {
      haltChild(other);
    }

    Status result = children_[selected]->executeTick();
    if (result != Status::Running) {
      // Terminal: re-evaluate the condition from Idle next tick.
      resetChildren();
    }
    return result;
  }
};

//---------------------------------------------------------------------
/// N case branches followed by one default branch (children = N + 1). Reads the
/// port "variable" as a string and the ports "case_1".."case_N" as case values,
/// ticking the first matching child or the default. Reactive to the variable:
/// re-selects every tick and halts the running child when the selection
/// changes.
class SwitchNode : public ControlNode {
 public:
  using ControlNode::ControlNode;

  size_t minChildren() const override { return 2; }

  void halt() override {
    running_ = kNone;
    ControlNode::halt();
  }

 protected:
  Status tick() override {
    const size_t default_idx = children_.size() - 1;
    if (case_keys_.size() != default_idx) {
      buildCaseKeys(default_idx);  // one-time, off the steady-state tick path
    }
    size_t selected = default_idx;

    if (auto var = getInput<std::string>("variable")) {
      for (size_t i = 0; i < default_idx; ++i) {
        auto c = getInput<std::string>(case_keys_[i]);
        if (c && *c == *var) {
          selected = i;
          break;
        }
      }
    }

    if (running_ != kNone && running_ != selected) {
      haltChild(running_);  // selection changed: stop the old branch
    }

    Status result = children_[selected]->executeTick();
    if (result == Status::Running) {
      running_ = selected;
    } else {
      // A terminal result resets every child, like the other Control nodes, so
      // a re-selected child runs again from its start instead of replaying a
      // retained result.
      resetChildren();
      running_ = kNone;
    }
    return result;
  }

  void buildCaseKeys(size_t n) {
    case_keys_.clear();
    case_keys_.reserve(n);
    for (size_t i = 0; i < n; ++i) {
      case_keys_.push_back("case_" + std::to_string(i + 1));
    }
  }

 private:
  static constexpr size_t kNone = std::numeric_limits<size_t>::max();
  size_t running_ = kNone;
  std::vector<std::string> case_keys_;  // "case_1".."case_N", built once
};

//---------------------------------------------------------------------
/// 2 or more children: children 0..N-2 are the "try" body and the last child is
/// the "catch". Runs the try body in order like a Sequence (a Running try child
/// is remembered and resumed; each Success advances), but a try Failure routes
/// to the catch instead of resetting. If every try child succeeds, returns
/// Success and never ticks the catch. On the first try Failure it commits to
/// the catch and ticks it in the same tick, returning Failure once the catch
/// reaches a terminal status - regardless of the catch's own result (the catch
/// is cleanup, not a recovery path); a Running catch keeps the node Running.
/// The catch commitment is a run-local latch, cleared on a terminal result or
/// halt(), so a later entry restarts at the try body. Not reactive.
class TryCatchNode : public ControlNode {
 public:
  using ControlNode::ControlNode;

  size_t minChildren() const override { return 2; }

  void halt() override {
    current_ = 0;
    in_catch_ = false;
    ControlNode::halt();
  }

 protected:
  Status tick() override {
    const size_t catch_idx = children_.size() - 1;

    // Try phase: run children [current_ .. catch_idx) as a sequence. A Running
    // try child keeps the node Running (resumed next tick); the first Failure
    // commits to the catch in this same tick.
    if (!in_catch_) {
      while (current_ < catch_idx) {
        const Status child = children_[current_]->executeTick();
        if (child == Status::Running) {
          return Status::Running;
        }
        if (child == Status::Failure) {
          // Commit to the catch; current_ is left as-is (reset() clears it).
          in_catch_ = true;
          break;
        }
        ++current_;  // Success: advance to the next try child
      }
      if (!in_catch_) {
        reset();
        return Status::Success;  // every try child succeeded
      }
    }

    // Catch phase: run the catch child to completion. The verdict is Failure
    // regardless of the catch's own result.
    const Status catch_result = children_[catch_idx]->executeTick();
    if (catch_result == Status::Running) {
      return Status::Running;
    }
    reset();
    return Status::Failure;
  }

 private:
  // Return to the try phase, resetting all children to Idle so a later entry
  // restarts from the first try child.
  void reset() {
    resetChildren();
    current_ = 0;
    in_catch_ = false;
  }

  size_t current_ = 0;     // current try child while in the try phase
  bool in_catch_ = false;  // latched once a try child fails
};

}  // namespace actree

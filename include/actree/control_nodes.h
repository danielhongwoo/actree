#pragma once

#include <cstddef>
#include <set>
#include <vector>

#include "actree/tree_node.h"

namespace actree
{
/// Base class for nodes with 1..N children. Children are owned by the Tree;
/// the control node keeps non-owning pointers.
class ControlNode : public TreeNode
{
public:
  using TreeNode::TreeNode;

  NodeCategory category() const override { return NodeCategory::Control; }

  void addChild(TreeNode* child) { children_.push_back(child); }
  size_t childrenCount() const { return children_.size(); }
  const std::vector<TreeNode*>& children() const { return children_; }

  void halt() override
  {
    resetChildren();
    resetStatus();
  }

protected:
  std::vector<TreeNode*> children_;

  void haltChild(size_t i)
  {
    if (children_[i]->status() != Status::Idle)
    {
      children_[i]->halt();
    }
  }

  void resetChildren()
  {
    for (size_t i = 0; i < children_.size(); ++i)
    {
      haltChild(i);
    }
  }
};

//---------------------------------------------------------------------
/// Ticks children in order. Fails as soon as one fails (resetting progress).
/// Succeeds when all succeed. Remembers the running child across ticks.
class SequenceNode : public ControlNode
{
public:
  using ControlNode::ControlNode;

  void halt() override
  {
    current_ = 0;
    ControlNode::halt();
  }

protected:
  Status tick() override
  {
    while (current_ < children_.size())
    {
      Status child = children_[current_]->executeTick();
      if (child == Status::Running)
      {
        return Status::Running;
      }
      if (child == Status::Failure)
      {
        resetChildren();
        current_ = 0;
        return Status::Failure;
      }
      ++current_;   // Success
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
class SequenceWithMemoryNode : public ControlNode
{
public:
  using ControlNode::ControlNode;

  void halt() override
  {
    current_ = 0;
    ControlNode::halt();
  }

protected:
  Status tick() override
  {
    while (current_ < children_.size())
    {
      Status child = children_[current_]->executeTick();
      if (child == Status::Running)
      {
        return Status::Running;
      }
      if (child == Status::Failure)
      {
        // Keep current_ so we retry from here; reset from here onward.
        for (size_t i = current_; i < children_.size(); ++i)
        {
          haltChild(i);
        }
        return Status::Failure;
      }
      ++current_;   // Success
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
class FallbackNode : public ControlNode
{
public:
  using ControlNode::ControlNode;

  void halt() override
  {
    current_ = 0;
    ControlNode::halt();
  }

protected:
  Status tick() override
  {
    while (current_ < children_.size())
    {
      Status child = children_[current_]->executeTick();
      if (child == Status::Running)
      {
        return Status::Running;
      }
      if (child == Status::Success)
      {
        resetChildren();
        current_ = 0;
        return Status::Success;
      }
      ++current_;   // Failure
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
class ReactiveSequenceNode : public ControlNode
{
protected:
  Status tick() override
  {
    size_t success_count = 0;
    for (size_t index = 0; index < children_.size(); ++index)
    {
      Status child = children_[index]->executeTick();
      switch (child)
      {
        case Status::Running:
          for (size_t i = 0; i < children_.size(); ++i)
          {
            if (i != index)
            {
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
    return (success_count == children_.size()) ? Status::Success : Status::Running;
  }

public:
  using ControlNode::ControlNode;
};

/// Reactive counterpart of Fallback: succeeds if any child succeeds, fails
/// only if all fail, re-evaluating from the start each tick.
class ReactiveFallbackNode : public ControlNode
{
protected:
  Status tick() override
  {
    size_t failure_count = 0;
    for (size_t index = 0; index < children_.size(); ++index)
    {
      Status child = children_[index]->executeTick();
      switch (child)
      {
        case Status::Running:
          for (size_t i = 0; i < children_.size(); ++i)
          {
            if (i != index)
            {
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
    return (failure_count == children_.size()) ? Status::Failure : Status::Running;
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
class ParallelNode : public ControlNode
{
public:
  using ControlNode::ControlNode;

  void halt() override
  {
    completed_.clear();
    ControlNode::halt();
  }

protected:
  Status tick() override
  {
    if (auto v = getInput<int>("success_count"))
    {
      success_threshold_ = *v;
    }
    if (auto v = getInput<int>("failure_count"))
    {
      failure_threshold_ = *v;
    }

    const size_t count = children_.size();
    const size_t success_th = resolveThreshold(success_threshold_);
    const size_t failure_th = resolveThreshold(failure_threshold_);

    if (count < success_th)
    {
      throw LogicError("Parallel: fewer children than success threshold");
    }

    size_t success_num = 0;
    size_t failure_num = 0;

    for (size_t i = 0; i < count; ++i)
    {
      bool already_done = completed_.count(i) != 0;
      Status child = already_done ? children_[i]->status() : children_[i]->executeTick();

      switch (child)
      {
        case Status::Success:
          completed_.insert(i);
          if (++success_num >= success_th)
          {
            completed_.clear();
            resetChildren();
            return Status::Success;
          }
          break;
        case Status::Failure:
          completed_.insert(i);
          ++failure_num;
          if (failure_num >= failure_th || failure_num > count - success_th)
          {
            completed_.clear();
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
  size_t resolveThreshold(int threshold) const
  {
    if (threshold < 0)
    {
      long v = static_cast<long>(children_.size()) + threshold + 1;
      return v > 0 ? static_cast<size_t>(v) : 0;
    }
    return static_cast<size_t>(threshold);
  }

  int success_threshold_ = -1;   // default: all children
  int failure_threshold_ = 1;    // default: any one failure
  std::set<size_t> completed_;
};

}   // namespace actree

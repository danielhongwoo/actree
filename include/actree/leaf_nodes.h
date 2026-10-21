#pragma once

#include <functional>
#include <utility>

#include "actree/tree_node.h"

namespace actree
{
/// Base class for nodes without children.
class LeafNode : public TreeNode
{
public:
  using TreeNode::TreeNode;
  NodeCategory category() const override { return NodeCategory::Leaf; }
};

/// A synchronous or asynchronous action. Override tick().
/// May return Running to signal "not finished yet".
class ActionNode : public LeafNode
{
public:
  using LeafNode::LeafNode;
};

/// A condition: must return Success or Failure (never Running). Override tick().
class ConditionNode : public LeafNode
{
public:
  using LeafNode::LeafNode;
};

/// The single, explicit model for long-running / asynchronous actions.
/// There are no coroutines or background threads: progress is expressed by
/// returning Running and being ticked again.
///
///  - first tick (Idle)      -> onStart()
///  - subsequent tick (Running) -> onRunning()
///  - halt() while Running   -> onHalted()
class StatefulActionNode : public ActionNode
{
public:
  using ActionNode::ActionNode;

  /// Called once when the action starts. Return Running to become async.
  virtual Status onStart() = 0;
  /// Called on every tick while the action is Running.
  virtual Status onRunning() = 0;
  /// Called when halted while Running. Place to do cleanup.
  virtual void onHalted() {}

  void halt() final
  {
    if (status() == Status::Running)
    {
      onHalted();
    }
    resetStatus();
  }

protected:
  Status tick() final
  {
    if (status() == Status::Idle)
    {
      Status s = onStart();
      if (s == Status::Idle)
      {
        throw LogicError("StatefulActionNode::onStart() must not return Idle");
      }
      return s;
    }
    if (status() == Status::Running)
    {
      Status s = onRunning();
      if (s == Status::Idle)
      {
        throw LogicError("StatefulActionNode::onRunning() must not return Idle");
      }
      return s;
    }
    return status();
  }
};

/// Wraps a std::function as an action, for quick definitions.
class SimpleActionNode : public ActionNode
{
public:
  using Functor = std::function<Status(TreeNode&)>;

  SimpleActionNode(std::string name, NodeConfig config, Functor fn) :
    ActionNode(std::move(name), std::move(config)), fn_(std::move(fn))
  {}

protected:
  Status tick() override { return fn_(*this); }

private:
  Functor fn_;
};

/// Wraps a std::function as a condition.
class SimpleConditionNode : public ConditionNode
{
public:
  using Functor = std::function<Status(TreeNode&)>;

  SimpleConditionNode(std::string name, NodeConfig config, Functor fn) :
    ConditionNode(std::move(name), std::move(config)), fn_(std::move(fn))
  {}

protected:
  Status tick() override
  {
    Status s = fn_(*this);
    if (s == Status::Running)
    {
      throw LogicError("A condition must never return Running");
    }
    return s;
  }

private:
  Functor fn_;
};

}   // namespace actree

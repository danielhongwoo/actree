#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <utility>

#include "actree/tree_node.h"

namespace actree {
/// Base class for nodes without children.
class LeafNode : public TreeNode {
 public:
  using TreeNode::TreeNode;
  NodeCategory category() const override { return NodeCategory::Leaf; }
};

/// A synchronous or asynchronous action. Override tick().
/// May return Running to signal "not finished yet".
class ActionNode : public LeafNode {
 public:
  using LeafNode::LeafNode;
};

/// A condition: must return Success or Failure (never Running). Override
/// tick().
class ConditionNode : public LeafNode {
 public:
  using LeafNode::LeafNode;

 protected:
  bool canBeRunning() const override { return false; }
};

/// Writes port "value" into the blackboard entry named by port "output_key",
/// then returns Success. "value" is a string literal, or a "{src}" reference
/// whose stored BlackboardValue is copied unchanged. Returns Failure when the
/// source "{src}" has no value or the write is rejected (read-only target).
class SetBlackboardNode : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    const Blackboard::Ptr& bb = config().blackboard;
    const PortsRemapping& ports = config().ports;
    auto key_it = ports.find("output_key");
    auto val_it = ports.find("value");
    if (!bb || key_it == ports.end() || val_it == ports.end()) {
      return Status::Failure;  // misconfigured
    }
    const std::string& key = key_it->second;  // a literal key name
    const std::string& value = val_it->second;

    BlackboardValue to_store;
    if (isBlackboardPointer(value)) {
      auto src = bb->get(stripBlackboardPointer(value));
      if (!src) {
        return Status::Failure;  // nothing to copy
      }
      to_store = *src;  // preserve the stored alternative
    } else {
      to_store = value;  // literal stored as string
    }
    return bb->setValue(key, std::move(to_store)) ? Status::Success
                                                  : Status::Failure;
  }
};

/// The default model for long-running / asynchronous actions: no coroutines,
/// no threads. Progress is expressed by returning Running and being ticked
/// again. (For a blocking call that cannot be chunked, see ThreadedActionNode.)
///
///  - first tick (Idle)      -> onStart()
///  - subsequent tick (Running) -> onRunning()
///  - halt() while Running   -> onHalted()
class StatefulActionNode : public ActionNode {
 public:
  using ActionNode::ActionNode;

  /// Called once when the action starts. Return Running to become async.
  virtual Status onStart() = 0;
  /// Called on every tick while the action is Running.
  virtual Status onRunning() = 0;
  /// Called when halted while Running. Place to do cleanup.
  virtual void onHalted() {}

  void halt() final {
    if (status() == Status::Running) {
      onHalted();
    }
    resetStatus();
  }

 protected:
  Status tick() final {
    if (status() == Status::Idle) {
      Status s = onStart();
      if (s == Status::Idle) {
        throw LogicError("StatefulActionNode::onStart() must not return Idle");
      }
      return s;
    }
    if (status() == Status::Running) {
      Status s = onRunning();
      if (s == Status::Idle) {
        throw LogicError(
            "StatefulActionNode::onRunning() must not return Idle");
      }
      return s;
    }
    return status();
  }
};

/// Opt-in action for a genuinely blocking call that cannot be chunked into
/// ticks. The blocking work runs on a worker thread while the tree keeps
/// ticking; completion is reported through the tick interface.
///
///  - onStart()          : tick thread, before the worker; read input ports
///  - work()             : worker thread; the blocking work; must NOT touch the
///                         blackboard or call tickTime() (capture it in
///                         onStart()); poll isHaltRequested()
///  - onComplete(result) : tick thread, after the worker; write output ports
///
/// halt() requests cancellation and then joins the worker (a thread cannot be
/// forcibly killed). The owner must halt a running node before destroying it.
/// Prefer StatefulActionNode whenever the work can be chunked into ticks.
class ThreadedActionNode : public ActionNode {
 public:
  using ActionNode::ActionNode;

  void halt() final {
    halt_requested_.store(true, std::memory_order_relaxed);
    if (future_.valid()) {
      future_.wait();  // cooperative join
    }
    resetStatus();
  }

 protected:
  /// Tick thread, before the worker starts. Read input ports here.
  virtual void onStart() {}
  /// Worker thread. Do the blocking work. Must not touch the blackboard. Poll
  /// isHaltRequested() and return promptly when it is set.
  virtual Status work() = 0;
  /// Tick thread, after the worker finishes. Write output ports here.
  virtual void onComplete(Status /*result*/) {}

  bool isHaltRequested() const {
    return halt_requested_.load(std::memory_order_relaxed);
  }

  Status tick() final {
    if (status() == Status::Idle) {
      halt_requested_.store(false, std::memory_order_relaxed);
      onStart();
      future_ = std::async(std::launch::async, [this] {
        try {
          return work();
        } catch (...) {
          return Status::Failure;
        }
      });
      return Status::Running;
    }
    if (status() == Status::Running) {
      if (!future_.valid()) {
        return Status::Failure;
      }
      if (future_.wait_for(std::chrono::seconds(0)) !=
          std::future_status::ready) {
        return Status::Running;
      }
      Status s = future_.get();
      if (s == Status::Idle) {
        s = Status::Failure;  // work() must not return Idle
      }
      onComplete(s);
      return s;
    }
    return status();  // latched Success/Failure until halt resets it
  }

 private:
  std::future<Status> future_;
  std::atomic<bool> halt_requested_{false};
};

/// Wraps a std::function as an action, for quick definitions.
class SimpleActionNode : public ActionNode {
 public:
  using Functor = std::function<Status(TreeNode&)>;

  SimpleActionNode(std::string name, NodeConfig config, Functor fn)
      : ActionNode(std::move(name), std::move(config)), fn_(std::move(fn)) {}

 protected:
  Status tick() override { return fn_(*this); }

 private:
  Functor fn_;
};

/// Wraps a std::function as a condition.
class SimpleConditionNode : public ConditionNode {
 public:
  using Functor = std::function<Status(TreeNode&)>;

  SimpleConditionNode(std::string name, NodeConfig config, Functor fn)
      : ConditionNode(std::move(name), std::move(config)), fn_(std::move(fn)) {}

 protected:
  Status tick() override {
    Status s = fn_(*this);
    if (s == Status::Running) {
      throw LogicError("A condition must never return Running");
    }
    return s;
  }

 private:
  Functor fn_;
};

}  // namespace actree

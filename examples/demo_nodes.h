#pragma once

// Shared demo leaf nodes and small run helpers for the example apps.
//
// Each example under examples/ is a standalone app focused on ONE concept (see
// examples/README.md). The reusable demo leaves and the tick/print helpers live
// here so each app stays short and centered on the tree it demonstrates. These
// are teaching nodes, not part of the library; an application supplies its own
// actions and conditions.

#include <iostream>
#include <string>

#include "actree/actree.h"

namespace actree_demo {

// A chunked async action: succeeds on its Nth tick ("ticks", default 2),
// returning Running on the earlier ticks. Models work spanning several ticks,
// so Parallel progress and reactive halting are observable. Re-entrant:
// onStart() re-initializes on every activation; onHalted() reports where it
// stopped.
class RunFor : public actree::StatefulActionNode {
 public:
  using actree::StatefulActionNode::StatefulActionNode;

  actree::Status onStart() override {
    total_ = getInput<int>("ticks").value_or(2);
    elapsed_ = 1;
    std::cout << "  [RunFor] " << name() << " start (ticks=" << total_ << ")\n";
    return elapsed_ >= total_ ? actree::Status::Success
                              : actree::Status::Running;
  }

  actree::Status onRunning() override {
    ++elapsed_;
    if (elapsed_ >= total_) {
      std::cout << "  [RunFor] " << name() << " done\n";
      return actree::Status::Success;
    }
    std::cout << "  [RunFor] " << name() << " running " << elapsed_ << "/"
              << total_ << "\n";
    return actree::Status::Running;
  }

  void onHalted() override {
    std::cout << "  [RunFor] " << name() << " halted at " << elapsed_ << "/"
              << total_ << "\n";
  }

 private:
  int total_ = 0;
  int elapsed_ = 0;
};

// A condition true for its first "ticks" evaluations (default 3), then false. A
// changing guard, so re-checking it every tick (ReactiveSequence, WhileDoElse)
// is observable; also gives KeepRunningUntilFailure a child that eventually
// fails. The count spans the node's lifetime (not reset on halt), so
// re-entering it does not re-arm the guard.
class TrueForTicks : public actree::ConditionNode {
 public:
  using actree::ConditionNode::ConditionNode;

 protected:
  actree::Status tick() override {
    const int limit = getInput<int>("ticks").value_or(3);
    const bool value = count_ < limit;
    ++count_;
    std::cout << "  [TrueForTicks] " << name() << " eval " << count_ << " -> "
              << (value ? "true" : "false") << "\n";
    return value ? actree::Status::Success : actree::Status::Failure;
  }

 private:
  int count_ = 0;
};

// The mirror of TrueForTicks: false for its first "ticks" evaluations
// (default 3), then true. A guard that recovers, used to show ReactiveFallback
// halting a running lower-priority child once the primary starts succeeding.
class FalseForTicks : public actree::ConditionNode {
 public:
  using actree::ConditionNode::ConditionNode;

 protected:
  actree::Status tick() override {
    const int limit = getInput<int>("ticks").value_or(3);
    const bool value = count_ >= limit;
    ++count_;
    std::cout << "  [FalseForTicks] " << name() << " eval " << count_ << " -> "
              << (value ? "true" : "false") << "\n";
    return value ? actree::Status::Success : actree::Status::Failure;
  }

 private:
  int count_ = 0;
};

// Registers the reusable demo palette: the leaves above plus trivial Say /
// Succeed / Fail actions and a CheckFlag condition (reads a bool "flag" port).
// An app calls this, then builds a tree referencing the subset it needs.
inline void registerDemoNodes(actree::ActionTreeFactory& factory) {
  factory.registerNodeType<RunFor>("RunFor");
  factory.registerNodeType<TrueForTicks>("TrueForTicks");
  factory.registerNodeType<FalseForTicks>("FalseForTicks");
  factory.registerSimpleAction("Say", [](actree::TreeNode& n) {
    auto msg = n.getInput<std::string>("message");
    std::cout << "  [Say] " << n.name() << ": "
              << (msg ? *msg : std::string("<no message>")) << "\n";
    return actree::Status::Success;
  });
  factory.registerSimpleAction("Succeed", [](actree::TreeNode& n) {
    std::cout << "  [Succeed] " << n.name() << "\n";
    return actree::Status::Success;
  });
  factory.registerSimpleAction("Fail", [](actree::TreeNode& n) {
    std::cout << "  [Fail] " << n.name() << "\n";
    return actree::Status::Failure;
  });
  factory.registerSimpleCondition("CheckFlag", [](actree::TreeNode& n) {
    const bool value = n.getInput<bool>("flag").value_or(false);
    std::cout << "  [CheckFlag] " << n.name() << " -> "
              << (value ? "true" : "false") << "\n";
    return value ? actree::Status::Success : actree::Status::Failure;
  });
}

// Ticks a built tree to completion, printing a concept banner and the result.
// Returns 0 (the demo ran). The tree's Success/Failure is shown in the output,
// not encoded in the exit code, because some demos end in Failure by design.
inline int runTree(actree::Tree& tree, const std::string& title) {
  std::cout << "=== " << title << " ===\n";
  actree::Status result = tree.tickWhileRunning();
  std::cout << "=== result: " << actree::toString(result) << " ===\n\n";
  return 0;
}

// Builds a tree from inline JSON and ticks it. Returns 2 on a build error
// (a bug in the demo's JSON), otherwise 0. Chain several with |= to run them
// in order and surface any build error: `rc |= runJson(...);`.
inline int runJson(actree::ActionTreeFactory& factory, const std::string& title,
                   const std::string& json) {
  actree::Result<actree::Tree> built = factory.createTreeFromJson(json);
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 2;
  }
  return runTree(built.value(), title);
}

}  // namespace actree_demo

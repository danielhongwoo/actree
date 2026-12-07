#pragma once

// Shared demo leaf nodes and run helpers for the example apps, so each app
// stays centered on the tree it demonstrates (see examples/README.md). These
// are teaching nodes, not part of the library.

#include <iostream>
#include <string>

#include "actree/actree.h"

namespace actree_demo {

// An async action that succeeds on its Nth tick ("ticks", default 2) and
// returns Running before that. Re-entrant: onStart() re-initializes it on every
// activation.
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

// A condition true for its first "ticks" evaluations (default 3), then false: a
// guard that changes, so per-tick re-checks are visible. The count spans the
// node's lifetime (not reset on halt), so re-entering it does not re-arm it.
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
// (default 3), then true: a guard that recovers.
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

// Registers the demo palette: the leaves above plus trivial Say / Succeed /
// Fail actions and a CheckFlag condition (reads a bool "flag" port).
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

// Ticks a built tree to completion, printing a banner and the result. Returns 0
// (the demo ran): some demos end in Failure by design, so the result is
// printed, not encoded in the exit code.
inline int runTree(actree::Tree& tree, const std::string& title) {
  std::cout << "=== " << title << " ===\n";
  actree::Status result = tree.tickWhileRunning();
  std::cout << "=== result: " << actree::toString(result) << " ===\n\n";
  return 0;
}

// Builds a tree from inline JSON and ticks it. Returns 2 on a build error,
// otherwise 0; chain calls with `rc |= runJson(...)` to surface any error.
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

// Example: watch and steer a running tree (TreeObserver + PreTickHook).
//
// A TreeObserver is told about every status change (node, previous -> next,
// tick index), which is the basis for logging, live visualization, and
// record/replay. A PreTickHook is consulted before each node's tick and may
// return a status that replaces the tick - for fault injection, substituting
// hardware-bound nodes in tests, or pausing in a debugger. Both are off by
// default; the tree does not own them, so they must outlive their use (or be
// detached with nullptr).

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <utility>

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

namespace {

// Prints every status change: a minimal live log. An observer only watches - it
// gets a const node and must not throw.
class PrintObserver : public TreeObserver {
 public:
  void onStatusChange(const TreeNode& node, Status previous, Status next,
                      uint64_t tick_index) noexcept override {
    std::cout << "    (observer) tick " << tick_index << ": " << node.name()
              << " " << toString(previous) << " -> " << toString(next) << "\n";
  }
};

// Forces the node with the given name to fail, without touching its code. Every
// other node ticks normally (nullopt).
class FailNode : public PreTickHook {
 public:
  explicit FailNode(std::string target) : target_(std::move(target)) {}

  std::optional<Status> onPreTick(const TreeNode& node,
                                  uint64_t /*tick_index*/) noexcept override {
    if (node.name() == target_) {
      std::cout << "    (hook) forcing " << target_ << " -> FAILURE\n";
      return Status::Failure;
    }
    return std::nullopt;
  }

 private:
  std::string target_;
};

}  // namespace

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);

  // Fallback { Sequence { CheckFlag "sensor-ok", RunFor "work" (3 ticks) },
  //            Say "recover" }
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": {
      "type": "Fallback", "name": "root",
      "children": [
        { "type": "Sequence", "name": "normal",
          "children": [
            { "type": "CheckFlag", "name": "sensor-ok", "ports": { "flag": true } },
            { "type": "RunFor", "name": "work", "ports": { "ticks": 3 } }
          ]
        },
        { "type": "Say", "name": "recover", "ports": { "message": "fall back to safe mode" } }
      ]
    }
  })");
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 2;
  }
  Tree& tree = built.value();

  // 1. The observer logs every transition across the three ticks "work" needs.
  //    On tick 2 "work", "normal", and "root" stay RUNNING, so no observer line
  //    appears for them: the observer reports changes, not ticks.
  PrintObserver observer;
  tree.setObserver(&observer);
  actree_demo::runTree(tree, "TreeObserver logs every status change");

  // 2. Attached between runs (nothing is RUNNING), the hook forces "sensor-ok"
  //    to fail, so the Fallback takes the recovery branch; CheckFlag's own
  //    tick() is never called. The tick index keeps counting root ticks over
  //    the tree's lifetime, so this run is tick 4, not tick 1.
  FailNode fault("sensor-ok");
  tree.setPreTickHook(&fault);
  actree_demo::runTree(tree, "PreTickHook injects a fault");

  // 3. Detached again, the tree runs normally and silently.
  tree.setPreTickHook(nullptr);
  tree.setObserver(nullptr);
  return actree_demo::runTree(tree, "hook and observer detached");
}

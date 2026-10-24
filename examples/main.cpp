#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// ---------------------------------------------------------------------------
// Demo node palette
//
// The library ships the control / decorator / built-in action nodes (Sequence,
// Fallback, Parallel, Switch, IfThenElse, Repeat, Delay, SetBlackboard, ...).
// An application supplies the leaf actions and conditions. This runner registers
// a small palette of demo leaves so the trees under trees/ can exercise the main
// built-in families. Each node prints what it does, so a run shows the tick
// order.
// ---------------------------------------------------------------------------

// --- Robot-themed nodes (used by trees/sample.json) ---

// A simple action that prints its "message" port and succeeds.
class SaySomething : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    auto msg = getInput<std::string>("message");
    std::cout << "[SaySomething] " << (msg ? *msg : std::string("<no message>"))
              << "\n";
    return Status::Success;
  }
};

// An async action: Running for two ticks, then Success.
class ApproachObject : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;

  Status onStart() override {
    ticks_ = 0;
    std::cout << "[ApproachObject] start\n";
    return Status::Running;
  }

  Status onRunning() override {
    if (++ticks_ >= 2) {
      std::cout << "[ApproachObject] arrived\n";
      return Status::Success;
    }
    std::cout << "[ApproachObject] moving...\n";
    return Status::Running;
  }

  void onHalted() override { std::cout << "[ApproachObject] halted\n"; }

 private:
  int ticks_ = 0;
};

// --- Generic teaching nodes (used by the feature trees under trees/) ---

// A chunked async action: stays Running for "ticks" ticks (default 2), then
// Succeeds. Models work spanning several ticks, so Parallel progress and
// reactive halting are observable. halt() while Running reports where it
// stopped.
class RunFor : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;

  Status onStart() override {
    total_ = getInput<int>("ticks").value_or(2);
    elapsed_ = 1;
    std::cout << "[RunFor] " << name() << " start (ticks=" << total_ << ")\n";
    return elapsed_ >= total_ ? Status::Success : Status::Running;
  }

  Status onRunning() override {
    ++elapsed_;
    if (elapsed_ >= total_) {
      std::cout << "[RunFor] " << name() << " done\n";
      return Status::Success;
    }
    std::cout << "[RunFor] " << name() << " running " << elapsed_ << "/"
              << total_ << "\n";
    return Status::Running;
  }

  void onHalted() override {
    std::cout << "[RunFor] " << name() << " halted at " << elapsed_ << "/"
              << total_ << "\n";
  }

 private:
  int total_ = 0;
  int elapsed_ = 0;
};

// A condition that is true for its first "ticks" evaluations (default 3), then
// false. A changing guard, so re-checking it every tick (ReactiveSequence,
// WhileDoElse) is observable. The count spans the node's lifetime (it is not
// reset on halt), so re-entering it does not re-arm the guard.
class TrueForTicks : public ConditionNode {
 public:
  using ConditionNode::ConditionNode;

 protected:
  Status tick() override {
    const int limit = getInput<int>("ticks").value_or(3);
    const bool value = count_ < limit;
    ++count_;
    std::cout << "[TrueForTicks] " << name() << " eval " << count_ << " -> "
              << (value ? "true" : "false") << "\n";
    return value ? Status::Success : Status::Failure;
  }

 private:
  int count_ = 0;
};

static std::string readFile(const std::string& path) {
  std::ifstream file(path);
  if (!file) {
    throw std::runtime_error("cannot open file: " + path);
  }
  std::stringstream ss;
  ss << file.rdbuf();
  return ss.str();
}

int main(int argc, char** argv) {
  const std::string path = (argc > 1) ? argv[1] : "trees/sample.json";

  ActionTreeFactory factory;

  // Robot-themed nodes for trees/sample.json.
  factory.registerNodeType<SaySomething>("SaySomething");
  factory.registerNodeType<ApproachObject>("ApproachObject");
  factory.registerSimpleCondition("IsBatteryOk", [](TreeNode&) {
    std::cout << "[IsBatteryOk] battery ok\n";
    return Status::Success;
  });
  factory.registerSimpleAction("OpenGripper", [](TreeNode&) {
    std::cout << "[OpenGripper]\n";
    return Status::Success;
  });
  factory.registerSimpleAction("CloseGripper", [](TreeNode&) {
    std::cout << "[CloseGripper]\n";
    return Status::Success;
  });

  // Generic teaching nodes for the feature trees.
  factory.registerNodeType<RunFor>("RunFor");
  factory.registerNodeType<TrueForTicks>("TrueForTicks");
  factory.registerSimpleAction("Say", [](TreeNode& n) {
    auto msg = n.getInput<std::string>("message");
    std::cout << "[Say] " << n.name() << ": "
              << (msg ? *msg : std::string("<no message>")) << "\n";
    return Status::Success;
  });
  factory.registerSimpleAction("Succeed", [](TreeNode& n) {
    std::cout << "[Succeed] " << n.name() << "\n";
    return Status::Success;
  });
  factory.registerSimpleAction("Fail", [](TreeNode& n) {
    std::cout << "[Fail] " << n.name() << "\n";
    return Status::Failure;
  });
  factory.registerSimpleCondition("CheckFlag", [](TreeNode& n) {
    const bool value = n.getInput<bool>("flag").value_or(false);
    std::cout << "[CheckFlag] " << n.name() << " -> "
              << (value ? "true" : "false") << "\n";
    return value ? Status::Success : Status::Failure;
  });

  std::string json;
  try {
    json = readFile(path);
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
  }

  Result<Tree> built = factory.createTreeFromJson(json);
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 2;
  }

  Tree& tree = built.value();
  std::cout << "--- ticking tree: " << path << " ---\n";
  Status result = tree.tickWhileRunning();
  std::cout << "--- result: " << toString(result) << " ---\n";
  return (result == Status::Success) ? 0 : 1;
}

// Example: load a behavior tree from a JSON file and tick it to completion.
//
// This is the "author in JSON, load from disk" workflow: pass a tree file as
// argv[1] (default trees/sample.json). The runner registers the robot-themed
// nodes that sample.json uses, plus the shared demo palette (demo_nodes.h) so
// it can also tick the trees written for the other examples. Each node prints
// as it runs, so the tick order is visible. Exit code: 0 on Success, 1 on
// Failure, 2 on a file or build error.

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "actree/actree.h"
#include "demo_nodes.h"

using namespace actree;

// --- Robot-themed nodes used by trees/sample.json ---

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

  // Reusable demo palette, so this runner can also tick the example trees.
  actree_demo::registerDemoNodes(factory);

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

  std::string json;
  try {
    // codeql[cpp/path-injection] the user's own file, read with their rights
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

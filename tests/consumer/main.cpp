// Builds and ticks a tree with a ThreadedActionNode, so linking also exercises
// the thread library that actree propagates to its consumers.
#include <iostream>

#include "actree/actree.h"

namespace {
class Work : public actree::ThreadedActionNode {
 public:
  using actree::ThreadedActionNode::ThreadedActionNode;

 protected:
  actree::Status work() override { return actree::Status::Success; }
};
}  // namespace

int main() {
  actree::ActionTreeFactory factory;
  factory.registerNodeType<Work>("Work");
  actree::Result<actree::Tree> built =
      factory.createTreeFromJson(R"({ "root": { "type": "Work" } })");
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 1;
  }
  const actree::Status result = built.value().tickWhileRunning();
  std::cout << "consumer: " << actree::toString(result) << "\n";
  return result == actree::Status::Success ? 0 : 1;
}

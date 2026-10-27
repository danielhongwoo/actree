// Example: custom nodes that exchange data through ports.
//
// A node reads typed values with getInput<T>("port") and writes them with
// setOutput("port", value). In the tree, the port is wired either to a literal
// ("min": 30) or to a blackboard entry ("level": "{battery}"), so one node's
// output becomes another node's input without the two knowing each other.
// Literal values, and blackboard entries stored as strings, are parsed with
// convertFromString<T>; specialize it to read a port as your own type. The
// application can also seed the blackboard before the run and read results
// back after it.

#include <cstddef>
#include <iostream>
#include <optional>
#include <string>
#include <variant>

#include "actree/actree.h"
#include "demo_nodes.h"

// A custom type a port can be read as.
struct Point2D {
  double x = 0;
  double y = 0;
};

// Teach actree to parse "x;y" into a Point2D. The specialization must live in
// namespace actree and be visible wherever getInput<Point2D> is used (in real
// code, a shared header). Throw on bad input: getInput turns that into nullopt.
namespace actree {
template <>
inline Point2D convertFromString<Point2D>(const std::string& str) {
  const auto bad = [&str]() {
    return RuntimeError("expected \"x;y\", got [" + str + "]");
  };
  const auto sep = str.find(';');
  if (sep == std::string::npos) {
    throw bad();
  }
  const std::string xs = str.substr(0, sep);
  const std::string ys = str.substr(sep + 1);
  std::size_t xn = 0;
  std::size_t yn = 0;
  const double x = std::stod(xs, &xn);  // throws on no number at all
  const double y = std::stod(ys, &yn);
  if (xn != xs.size() || yn != ys.size()) {
    throw bad();  // trailing junk, e.g. "1.5x;2" or "1;2;3"
  }
  return Point2D{x, y};
}
}  // namespace actree

using namespace actree;

namespace {

// Producer: writes the battery level to its "level" output port.
class ReadBattery : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    const int level = 23;  // pretend we asked the hardware
    std::cout << "  [ReadBattery] " << name() << ": level = " << level << "\n";
    return setOutput("level", level) ? Status::Success : Status::Failure;
  }
};

// Consumer: compares its "level" input to a "min" threshold (default 30).
class IsBatteryLow : public ConditionNode {
 public:
  using ConditionNode::ConditionNode;

 protected:
  Status tick() override {
    const std::optional<int> level = getInput<int>("level");
    const int min = getInput<int>("min").value_or(30);
    if (!level) {
      std::cout << "  [IsBatteryLow] " << name() << ": no level\n";
      return Status::Failure;
    }
    const bool low = *level < min;
    std::cout << "  [IsBatteryLow] " << name() << ": " << *level << " < " << min
              << " ? " << (low ? "yes" : "no") << "\n";
    return low ? Status::Success : Status::Failure;
  }
};

// Reads its "goal" port as a Point2D through the specialization above. A port
// that does not parse reads as nullopt, which this node reports as Failure.
class MoveTo : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    const std::optional<Point2D> goal = getInput<Point2D>("goal");
    if (!goal) {
      std::cout << "  [MoveTo] " << name() << ": bad or missing goal\n";
      return Status::Failure;
    }
    std::cout << "  [MoveTo] " << name() << ": moving to (" << goal->x << ", "
              << goal->y << ")\n";
    return Status::Success;
  }
};

}  // namespace

int main() {
  ActionTreeFactory factory;
  actree_demo::registerDemoNodes(factory);
  factory.registerNodeType<ReadBattery>("ReadBattery");
  factory.registerNodeType<IsBatteryLow>("IsBatteryLow");
  factory.registerNodeType<MoveTo>("MoveTo");

  // The application seeds "dock" before the run; the tree reads it as {dock}.
  // The blackboard holds only the built-in value types, so a custom type is
  // stored in its string form and parsed when read.
  Blackboard::Ptr bb = Blackboard::create();
  (void)bb->set("dock", std::string("0;0"));

  // ReadBattery writes {battery}; IsBatteryLow reads it. The low-battery branch
  // records the mode and drives to the dock; the second MoveTo shows a goal
  // that does not parse.
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": {
      "type": "Sequence",
      "children": [
        { "type": "ReadBattery", "name": "battery", "ports": { "level": "{battery}" } },
        { "type": "IsBatteryLow", "name": "low?", "ports": { "level": "{battery}", "min": 30 } },
        { "type": "SetBlackboard", "ports": { "output_key": "mode", "value": "charging" } },
        { "type": "MoveTo", "name": "to-dock", "ports": { "goal": "{dock}" } },
        { "type": "ForceSuccess",
          "children": [
            { "type": "MoveTo", "name": "typo", "ports": { "goal": "1.5,-2" } }
          ]
        }
      ]
    }
  })",
                                                  bb);
  if (!built) {
    std::cerr << "error: " << built.error() << "\n";
    return 2;
  }
  const int rc =
      actree_demo::runTree(built.value(), "Custom nodes wired through ports");

  // Read back what the tree wrote. get() returns an optional variant.
  if (auto battery = bb->get("battery")) {
    std::cout << "blackboard: battery = " << std::get<int>(*battery) << "\n";
  }
  if (auto mode = bb->get("mode")) {
    std::cout << "blackboard: mode = " << std::get<std::string>(*mode) << "\n";
  }
  return rc;
}

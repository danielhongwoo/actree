#pragma once

#include <memory>
#include <ostream>
#include <string>
#include <vector>

#include "actree/actree.h"

using namespace actree;

// Pretty-print Status in assertion failures.
namespace actree {
inline void PrintTo(const Status& s, std::ostream* os) { *os << toString(s); }
}  // namespace actree

// Owns nodes so raw pointers stay valid during a test.
struct Bag {
  std::vector<std::unique_ptr<TreeNode>> nodes;

  template <typename T, typename... Args>
  T* add(Args&&... args) {
    auto ptr = std::make_unique<T>(std::forward<Args>(args)...);
    T* raw = ptr.get();
    nodes.push_back(std::move(ptr));
    return raw;
  }
};

inline NodeConfig cfg() { return NodeConfig{}; }

inline NodeConfig cfgPorts(PortsRemapping ports) {
  NodeConfig c;
  c.ports = std::move(ports);
  return c;
}

// Returns a scripted sequence of statuses; repeats the last one. Resets on
// halt.
class Scripted : public ActionNode {
 public:
  Scripted(const std::string& n, const NodeConfig& c) : ActionNode(n, c) {}
  std::vector<Status> script;
  size_t idx = 0;
  int ticks = 0;
  int halts = 0;

  Status tick() override {
    ++ticks;
    Status s = script.empty()
                   ? Status::Success
                   : script[idx < script.size() ? idx : script.size() - 1];
    ++idx;
    return s;
  }
  void halt() override {
    ++halts;
    idx = 0;
    ActionNode::halt();
  }
};

// Fails `threshold` times (persistently, across halts), then succeeds.
class FailsThenSucceeds : public ActionNode {
 public:
  FailsThenSucceeds(const std::string& n, const NodeConfig& c)
      : ActionNode(n, c) {}
  int threshold = 0;
  int calls = 0;
  Status tick() override {
    ++calls;
    return (calls > threshold) ? Status::Success : Status::Failure;
  }
};

class RunOnce : public StatefulActionNode {
 public:
  RunOnce(const std::string& n, const NodeConfig& c)
      : StatefulActionNode(n, c) {}
  int started = 0, ran = 0, halted = 0;
  Status onStart() override {
    ++started;
    return Status::Running;
  }
  Status onRunning() override {
    ++ran;
    return Status::Success;
  }
  void onHalted() override { ++halted; }
};

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>

#include "actree/blackboard.h"
#include "actree/convert.h"
#include "actree/status.h"

namespace actree {
/// Structural category used by the factory to attach children correctly.
enum class NodeCategory {
  Leaf,      // 0 children  (Action / Condition)
  Control,   // 1..N children
  Decorator  // exactly 1 child
};

/// Maps a port name to either a literal value or a blackboard pointer "{key}".
using PortsRemapping = std::unordered_map<std::string, std::string>;

struct NodeConfig {
  Blackboard::Ptr blackboard;
  PortsRemapping ports;
};

/// Abstract base class for every node in a behavior tree.
class TreeNode {
 public:
  TreeNode(std::string name, NodeConfig config);
  virtual ~TreeNode() = default;

  /// Invokes tick() and records the resulting status. Never returns Idle.
  Status executeTick();

  /// Interrupts a RUNNING node and resets it (and its subtree) to Idle.
  virtual void halt();

  virtual NodeCategory category() const = 0;

  Status status() const { return status_; }
  const std::string& name() const { return name_; }
  uint16_t uid() const { return uid_; }
  const std::string& registrationId() const { return registration_id_; }
  const NodeConfig& config() const { return config_; }

  void setRegistrationId(std::string id) { registration_id_ = std::move(id); }

  /// Reads an input port. Returns nullopt if the port is not configured,
  /// the referenced blackboard entry is missing, or conversion fails.
  template <typename T>
  std::optional<T> getInput(const std::string& key) const;

  /// Writes an output port into the blackboard. Returns false if the port
  /// is not configured or no blackboard is available.
  template <typename T>
  bool setOutput(const std::string& key, const T& value);

  static bool isBlackboardPointer(const std::string& str) {
    return str.size() >= 2 && str.front() == '{' && str.back() == '}';
  }

  static std::string stripBlackboardPointer(const std::string& str) {
    return str.substr(1, str.size() - 2);
  }

 protected:
  /// The behavior implemented by each concrete node.
  virtual Status tick() = 0;

  void setStatus(Status new_status) { status_ = new_status; }
  void resetStatus() { status_ = Status::Idle; }

 private:
  std::string name_;
  Status status_ = Status::Idle;
  uint16_t uid_;
  std::string registration_id_;
  NodeConfig config_;
};

//---------------------------------------------------------------------
template <typename T>
inline std::optional<T> TreeNode::getInput(const std::string& key) const {
  auto it = config_.ports.find(key);
  if (it == config_.ports.end()) {
    return std::nullopt;
  }
  const std::string& value = it->second;

  if (!isBlackboardPointer(value)) {
    // Literal: parse from the string.
    try {
      return convertFromString<T>(value);
    } catch (...) {
      return std::nullopt;
    }
  }

  // Blackboard pointer "{key}": look up the live entry.
  if (!config_.blackboard) {
    return std::nullopt;
  }
  const std::string bb_key = stripBlackboardPointer(value);
  std::optional<BlackboardValue> stored = config_.blackboard->get(bb_key);
  if (!stored) {
    return std::nullopt;
  }
  // Exact type match (only when T is a blackboard-storable type).
  if constexpr (is_blackboard_type_v<T>) {
    if (const T* typed = std::get_if<T>(&*stored)) {
      return *typed;
    }
  }
  // Stored as string -> convert.
  if (const std::string* as_str = std::get_if<std::string>(&*stored)) {
    try {
      return convertFromString<T>(*as_str);
    } catch (...) {
      return std::nullopt;
    }
  }
  return std::nullopt;
}

template <typename T>
inline bool TreeNode::setOutput(const std::string& key, const T& value) {
  if (!config_.blackboard) {
    return false;
  }
  auto it = config_.ports.find(key);
  if (it == config_.ports.end()) {
    return false;
  }
  std::string bb_key = it->second;
  if (isBlackboardPointer(bb_key)) {
    bb_key = stripBlackboardPointer(bb_key);
  }
  config_.blackboard->set(bb_key, value);
  return true;
}

}  // namespace actree

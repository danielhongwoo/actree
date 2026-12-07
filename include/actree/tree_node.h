#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#include "actree/blackboard.h"
#include "actree/clock.h"
#include "actree/convert.h"
#include "actree/status.h"

namespace actree {
class TreeNode;
class Tree;
class ActionTreeFactory;

/// Optional, read-only tap notified whenever a node's recorded status changes
/// (including halt-induced transitions). It is given status values and a const
/// node reference (for index()/name()); it must not mutate the tree. Foundation
/// for logging, live visualization, and record/replay.
class TreeObserver {
 public:
  TreeObserver() = default;
  TreeObserver(const TreeObserver&) = delete;
  TreeObserver& operator=(const TreeObserver&) = delete;
  TreeObserver(TreeObserver&&) = delete;
  TreeObserver& operator=(TreeObserver&&) = delete;
  virtual ~TreeObserver() = default;
  // A noexcept boundary (see coding guidelines 3.3): an observer must not
  // throw.
  virtual void onStatusChange(const TreeNode& node, Status previous,
                              Status next, uint64_t tick_index) noexcept = 0;
};

/// Optional tap consulted before a node's tick(). Returns a forced status to
/// override the tick (tick() is then not called), or nullopt to let the node
/// tick normally. Foundation for fault injection, test substitution, and
/// pause/breakpoint control.
class PreTickHook {
 public:
  PreTickHook() = default;
  PreTickHook(const PreTickHook&) = delete;
  PreTickHook& operator=(const PreTickHook&) = delete;
  PreTickHook(PreTickHook&&) = delete;
  PreTickHook& operator=(PreTickHook&&) = delete;
  virtual ~PreTickHook() = default;
  // A noexcept boundary (see coding guidelines 3.3): a hook must not throw.
  virtual std::optional<Status> onPreTick(const TreeNode& node,
                                          uint64_t tick_index) noexcept = 0;
};

/// Tree-scoped state every node can reach: the instrumentation taps (off by
/// default - null pointers - so an uninstrumented tree pays only a null check)
/// and the tick bookkeeping that Tree advances once per root tick: the tick
/// index and the tick time (see core spec "Time").
struct TreeInstrumentation {
  TreeObserver* observer = nullptr;
  PreTickHook* pre_tick = nullptr;
  uint64_t tick_index = 0;
  Clock* clock = nullptr;  // nullptr: the default clock
  std::chrono::nanoseconds tick_time{0};
  std::chrono::nanoseconds last_reading{0};
  bool has_reading = false;  // false until the first read after build/setClock
  bool in_tick = false;
};

/// Structural category used by the factory to attach children correctly.
enum class NodeCategory {
  Leaf,       // 0 children  (Action / Condition)
  Control,    // 1..N children
  Decorator,  // exactly 1 child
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
  // `config` is kept by the node: taken by value, then moved into the member.
  // codeql[cpp/large-parameter] intentional, see above
  TreeNode(std::string name, NodeConfig config);
  virtual ~TreeNode() = default;

  // A node has identity (uid) and is owned via unique_ptr; it is never copied
  // or moved.
  TreeNode(const TreeNode&) = delete;
  TreeNode& operator=(const TreeNode&) = delete;
  TreeNode(TreeNode&&) = delete;
  TreeNode& operator=(TreeNode&&) = delete;

  /// Invokes tick() and records the resulting status. Never returns Idle.
  Status executeTick();

  /// Interrupts a RUNNING node and resets it (and its subtree) to Idle.
  virtual void halt();

  /// The structural category. Implementations must not throw (core spec
  /// "Node model"); the built-in bases return a constant.
  virtual NodeCategory category() const = 0;

  Status status() const { return status_; }
  const std::string& name() const { return name_; }
  /// Diagnostic, process-local id. Not unique within a tree and not stable
  /// across rebuilds; identify nodes by index() instead.
  uint16_t uid() const { return uid_; }
  /// Node index: the pre-order position of this node in the fully expanded
  /// tree (root = 0), assigned at build time. Same expanded graph -> same
  /// indices, across processes and rebuilds. 0 for a node outside any tree.
  size_t index() const noexcept { return index_; }
  const std::string& registrationId() const { return registration_id_; }
  const NodeConfig& config() const { return config_; }

  /// Read-only structure traversal: the children in declaration order (which
  /// is index order). Leaf nodes have none; an out-of-range i yields nullptr.
  /// Neither allocates nor throws.
  virtual size_t childCount() const noexcept { return 0; }
  virtual const TreeNode* child(size_t /*i*/) const noexcept { return nullptr; }

  /// Attaches the tree-scoped instrumentation (called by Tree at build time).
  void setInstrumentation(const TreeInstrumentation* instr) { instr_ = instr; }

  /// The current tick time (see core spec "Time"). A node that belongs to no
  /// tree reads the default clock on each call.
  std::chrono::nanoseconds tickTime() const noexcept {
    return instr_ != nullptr ? instr_->tick_time : defaultClock().now();
  }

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

  /// Whether this node may ever be Running. Conditions override this to false,
  /// which also rejects a pre-tick hook forcing Running on a condition.
  virtual bool canBeRunning() const { return true; }

  /// Records the status and, on an actual change, notifies the observer. All
  /// status transitions (ticks and halt resets) funnel through here.
  void setStatus(Status new_status) {
    Status previous = status_;
    status_ = new_status;
    if (new_status != previous && instr_ != nullptr &&
        instr_->observer != nullptr) {
      instr_->observer->onStatusChange(*this, previous, new_status,
                                       instr_->tick_index);
    }
  }
  void resetStatus() { setStatus(Status::Idle); }

  const TreeInstrumentation* instrumentation() const { return instr_; }

 private:
  friend class Tree;               // setIndex, at build time
  friend class ActionTreeFactory;  // setRegistrationId, at build time

  // Build-time setters: the registration id and the index never change after
  // the tree is built (see core spec "Node model").
  void setRegistrationId(std::string id) { registration_id_ = std::move(id); }
  void setIndex(size_t index) noexcept { index_ = index; }

  std::string name_;
  Status status_ = Status::Idle;
  uint16_t uid_;
  size_t index_ = 0;
  std::string registration_id_;
  NodeConfig config_;
  const TreeInstrumentation* instr_ = nullptr;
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
  return config_.blackboard->set(bb_key, value);
}

}  // namespace actree

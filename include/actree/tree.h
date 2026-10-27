#pragma once

#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "actree/blackboard.h"
#include "actree/clock.h"
#include "actree/tree_node.h"

namespace actree {
/// Owns all nodes of an instantiated behavior tree and drives ticking.
class Tree {
 public:
  Tree() = default;
  ~Tree() = default;
  // A moved-from Tree has no root (tickOnce throws "no root") and no
  // instrumentation; it may only be destroyed or assigned to.
  Tree(Tree&& other) noexcept
      : nodes_(std::move(other.nodes_)),
        root_(std::exchange(other.root_, nullptr)),
        blackboard_(std::move(other.blackboard_)),
        instr_(std::move(other.instr_)) {}
  Tree& operator=(Tree&& other) noexcept {
    if (this != &other) {
      nodes_ = std::move(other.nodes_);
      root_ = std::exchange(other.root_, nullptr);
      blackboard_ = std::move(other.blackboard_);
      instr_ = std::move(other.instr_);
    }
    return *this;
  }
  Tree(const Tree&) = delete;
  Tree& operator=(const Tree&) = delete;

  /// Ticks the root once and returns the resulting status. Reads the clock
  /// exactly once, before ticking the root, to advance the tick time.
  Status tickOnce() {
    if (!root_) {
      throw LogicError("Tree has no root");
    }
    InTick guard(*instr_);
    ++instr_->tick_index;
    advanceTickTime();
    return root_->executeTick();
  }

  /// Installs optional instrumentation (off by default). Set before ticking.
  void setObserver(TreeObserver* observer) { instr_->observer = observer; }
  void setPreTickHook(PreTickHook* hook) { instr_->pre_tick = hook; }

  /// Supplies the clock the tick time is read from (not owned); nullptr
  /// restores the default steady clock. Allowed between root ticks, also while
  /// the root is Running; the tick time continues without a jump. Calling it
  /// from within a tick throws LogicError.
  void setClock(Clock* clock) {
    if (instr_->in_tick) {
      throw LogicError("setClock called from within a tick");
    }
    instr_->clock = clock;
    instr_->has_reading = false;  // the next reading is a fresh baseline
  }

  /// The tick time of the most recent root tick (0 before the first).
  std::chrono::nanoseconds tickTime() const noexcept {
    return instr_->tick_time;
  }

  /// Ticks repeatedly until the root stops returning Running, sleeping between
  /// ticks. Returns the final status.
  Status tickWhileRunning(
      std::chrono::milliseconds sleep = std::chrono::milliseconds(1)) {
    Status status = tickOnce();
    while (status == Status::Running) {
      std::this_thread::sleep_for(sleep);
      status = tickOnce();
    }
    return status;
  }

  void halt() {
    if (root_) {
      root_->halt();
    }
  }

  TreeNode* root() const { return root_; }
  const Blackboard::Ptr& blackboard() const { return blackboard_; }
  const std::vector<std::unique_ptr<TreeNode>>& nodes() const { return nodes_; }

  // Used by the factory while building.
  TreeNode* own(std::unique_ptr<TreeNode> node) {
    node->setInstrumentation(instr_.get());
    TreeNode* raw = node.get();
    nodes_.push_back(std::move(node));
    return raw;
  }
  void setRoot(TreeNode* root) { root_ = root; }
  void setBlackboard(Blackboard::Ptr bb) { blackboard_ = std::move(bb); }

 private:
  // Marks the tree as inside tickOnce for the scope (also on exceptions).
  // Restores the previous value, so a nested tickOnce (itself a contract
  // violation) does not clear the outer tick's flag.
  class InTick {
   public:
    explicit InTick(TreeInstrumentation& instr)
        : instr_(instr), was_in_tick_(instr.in_tick) {
      instr_.in_tick = true;
    }
    ~InTick() { instr_.in_tick = was_in_tick_; }
    InTick(const InTick&) = delete;
    InTick& operator=(const InTick&) = delete;
    InTick(InTick&&) = delete;
    InTick& operator=(InTick&&) = delete;

   private:
    TreeInstrumentation& instr_;
    bool was_in_tick_;
  };

  // Reads the clock once and adds max(0, reading - previous reading) to the
  // tick time, saturating instead of overflowing. The first reading after
  // build or setClock only sets the baseline.
  void advanceTickTime() noexcept {
    Clock& clock = instr_->clock != nullptr ? *instr_->clock : defaultClock();
    const std::int64_t reading = clock.now().count();
    if (instr_->has_reading) {
      const std::int64_t previous = instr_->last_reading.count();
      if (reading > previous) {
        constexpr auto kMax = static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max());
        // Unsigned subtraction is exact here (reading > previous) and cannot
        // overflow the way the signed difference can.
        const std::uint64_t delta = static_cast<std::uint64_t>(reading) -
                                    static_cast<std::uint64_t>(previous);
        const auto total =
            static_cast<std::uint64_t>(instr_->tick_time.count());
        const std::uint64_t room = kMax - total;
        const std::uint64_t sum = delta < room ? total + delta : kMax;
        instr_->tick_time =
            std::chrono::nanoseconds(static_cast<std::int64_t>(sum));
      }
    }
    instr_->last_reading = std::chrono::nanoseconds(reading);
    instr_->has_reading = true;
  }

  std::vector<std::unique_ptr<TreeNode>> nodes_;
  TreeNode* root_ = nullptr;
  Blackboard::Ptr blackboard_;
  // Heap-held so its address stays stable when the Tree is moved (nodes keep a
  // raw pointer to it).
  std::unique_ptr<TreeInstrumentation> instr_ =
      std::make_unique<TreeInstrumentation>();
};

// Moving a Tree must not throw (nodes keep raw pointers into it; it is returned
// by move from the factory and stored in Result<Tree>).
static_assert(std::is_nothrow_move_constructible_v<Tree>);

}  // namespace actree

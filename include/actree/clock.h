#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace actree {

/// Time source for a tree (see core spec "Time"). The tree reads it once per
/// root tick and accumulates only the non-negative difference between
/// successive readings into its own tick time, so a reading may start anywhere
/// and may step backward (a simulator reset) without freezing timers.
class Clock {
 public:
  Clock() = default;
  Clock(const Clock&) = delete;
  Clock& operator=(const Clock&) = delete;
  Clock(Clock&&) = delete;
  Clock& operator=(Clock&&) = delete;
  virtual ~Clock() = default;

  /// The current reading from an arbitrary origin. A noexcept boundary (see
  /// coding guidelines 3.3.3): it must not fail, and should not allocate.
  /// Non-const so a clock may keep state (a recording or counting clock).
  virtual std::chrono::nanoseconds now() noexcept = 0;
};

/// The platform monotonic clock; the default when no clock is supplied.
class SteadyClock final : public Clock {
 public:
  std::chrono::nanoseconds now() noexcept override {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
  }
};

/// The shared default clock (stateless; no allocation).
inline Clock& defaultClock() noexcept {
  static SteadyClock clock;
  return clock;
}

/// A clock whose reading the host sets or advances explicitly - for tests,
/// lockstep simulation, and replay. Starts at 0. The reading is atomic, so the
/// host may set it from another thread (for example a simulator time callback)
/// while the tree reads it on the tick thread.
class ManualClock final : public Clock {
 public:
  std::chrono::nanoseconds now() noexcept override {
    return std::chrono::nanoseconds(ns_.load(std::memory_order_relaxed));
  }

  void set(std::chrono::nanoseconds t) noexcept {
    ns_.store(t.count(), std::memory_order_relaxed);
  }

  void advance(std::chrono::nanoseconds d) noexcept {
    ns_.fetch_add(d.count(), std::memory_order_relaxed);
  }

 private:
  std::atomic<std::int64_t> ns_{0};
};

}  // namespace actree

#pragma once

#include <stdexcept>
#include <string>

namespace actree {
/// Status returned by every node after a tick.
/// A node must never return Idle from tick(); Idle only means "not yet ticked".
enum class Status { Idle = 0, Running, Success, Failure };

inline const char* toString(Status s) {
  switch (s) {
    case Status::Idle:
      return "IDLE";
    case Status::Running:
      return "RUNNING";
    case Status::Success:
      return "SUCCESS";
    case Status::Failure:
      return "FAILURE";
  }
  return "UNKNOWN";
}

inline bool isCompleted(Status s) {
  return s == Status::Success || s == Status::Failure;
}

/// Thrown on structural/usage errors (wrong child count, bad ports, etc.).
class LogicError : public std::runtime_error {
 public:
  explicit LogicError(const std::string& msg) : std::runtime_error(msg) {}
};

/// Thrown on runtime errors (missing required port, etc.).
class RuntimeError : public std::runtime_error {
 public:
  explicit RuntimeError(const std::string& msg) : std::runtime_error(msg) {}
};

}  // namespace actree

#pragma once

#include <string>
#include <utility>

namespace actree {
/// A value-or-error result used for operations that can fail on bad input
/// (parsing, tree building). Preferred over exceptions for expected failures.
///
/// C++17 has no std::expected, so this is a minimal stand-in.
template <typename T>
class Result {
 public:
  // Implicit by design (absl::StatusOr-style: `return value;`).
  // NOLINTNEXTLINE(google-explicit-constructor,cppcoreguidelines-explicit-constructor)
  Result(T value) : ok_(true), value_(std::move(value)) {}

  static Result failure(std::string error) {
    Result r;
    r.ok_ = false;
    r.error_ = std::move(error);
    return r;
  }

  bool hasValue() const { return ok_; }
  explicit operator bool() const { return ok_; }

  const T& value() const { return value_; }
  T& value() { return value_; }

  const std::string& error() const { return error_; }

 private:
  Result() = default;

  bool ok_ = false;
  T value_{};
  std::string error_;
};

}  // namespace actree

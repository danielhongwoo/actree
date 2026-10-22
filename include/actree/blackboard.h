#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <variant>

namespace actree {
/// The fixed set of value types the blackboard can hold. These are exactly the
/// types convertFromString() supports, so a port can always be read either from
/// a live blackboard entry or from a string literal.
using BlackboardValue = std::variant<bool, int, long, unsigned, unsigned long,
                                      float, double, std::string>;

/// Compile-time check: is T one of the BlackboardValue alternatives?
template <typename T, typename Variant>
struct IsVariantAlternative;
template <typename T, typename... Ts>
struct IsVariantAlternative<T, std::variant<Ts...>>
    : std::disjunction<std::is_same<T, Ts>...> {};

template <typename T>
inline constexpr bool is_blackboard_type_v =
    IsVariantAlternative<T, BlackboardValue>::value;

/// A shared key/value store used for data flow between nodes. Values are held
/// in a bounded std::variant (no RTTI, no hidden allocation); typed access is
/// done through ports on TreeNode (getInput<T> / setOutput<T>).
///
/// The store is guarded by an internal mutex and the read accessor returns a
/// value by copy, so it is safe to use from more than one thread.
class Blackboard {
 public:
  using Ptr = std::shared_ptr<Blackboard>;

  static Ptr create() { return std::make_shared<Blackboard>(); }

  template <typename T>
  void set(const std::string& key, const T& value) {
    static_assert(is_blackboard_type_v<T>,
                  "Blackboard holds only the fixed BlackboardValue types");
    std::lock_guard<std::mutex> lock(mutex_);
    storage_[key] = BlackboardValue(value);
  }

  void setValue(const std::string& key, BlackboardValue value) {
    std::lock_guard<std::mutex> lock(mutex_);
    storage_[key] = std::move(value);
  }

  /// Returns a copy of the stored value, or nullopt if the key is absent.
  /// Returning by copy (not a pointer into storage) keeps the lock sufficient.
  std::optional<BlackboardValue> get(const std::string& key) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = storage_.find(key);
    if (it == storage_.end()) {
      return std::nullopt;
    }
    return it->second;
  }

  bool contains(const std::string& key) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return storage_.count(key) != 0;
  }

  void clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    storage_.clear();
  }

 private:
  mutable std::mutex mutex_;
  std::unordered_map<std::string, BlackboardValue> storage_;
};

}  // namespace actree

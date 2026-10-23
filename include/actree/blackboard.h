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

/// A boundary binding for a subtree scope: a child-scope key resolves either to
/// a key in the parent scope (bidirectional) or to a read-only literal.
struct ScopeBinding {
  enum class Kind { ParentKey, Literal };
  Kind kind = Kind::ParentKey;
  std::string value;  // parent-scope key, or the literal text
};

/// A shared key/value store used for data flow between nodes. Values are held
/// in a bounded std::variant (no RTTI, no hidden allocation); typed access is
/// done through ports on TreeNode (getInput<T> / setOutput<T>).
///
/// A blackboard is one scope. A subtree introduces a child scope with a parent
/// link and a boundary remap: a bound key is redirected to the parent scope,
/// an unbound key is private to this scope. The store is guarded by an internal
/// mutex and reads return a copy; resolution walks the chain one hop at a time,
/// locking each scope independently (no cross-scope atomicity).
class Blackboard {
 public:
  using Ptr = std::shared_ptr<Blackboard>;

  static Ptr create() { return std::make_shared<Blackboard>(); }

  /// Creates a child scope whose keys listed in `remap` are bound to the
  /// parent.
  static Ptr createChild(Ptr parent,
                         std::unordered_map<std::string, ScopeBinding> remap) {
    auto bb = std::make_shared<Blackboard>();
    bb->parent_ = std::move(parent);
    bb->remap_ = std::move(remap);
    return bb;
  }

  template <typename T>
  [[nodiscard]] bool set(const std::string& key, const T& value) {
    static_assert(is_blackboard_type_v<T>,
                  "Blackboard holds only the fixed BlackboardValue types");
    return setValue(key, BlackboardValue(value));
  }

  /// Writes a value, following a boundary binding to the parent scope. Returns
  /// false if the key is bound to a read-only literal.
  [[nodiscard]] bool setValue(const std::string& key, BlackboardValue value) {
    Ptr parent;
    std::string resolved;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto rit = remap_.find(key);
      if (rit == remap_.end()) {
        storage_[key] = std::move(value);
        return true;
      }
      if (rit->second.kind == ScopeBinding::Kind::Literal) {
        return false;  // read-only literal binding
      }
      parent = parent_;
      resolved = rit->second.value;
    }
    return parent ? parent->setValue(resolved, std::move(value)) : false;
  }

  /// Returns a copy of the stored value, following a boundary binding to the
  /// parent scope, or nullopt if the key is absent anywhere along the chain.
  std::optional<BlackboardValue> get(const std::string& key) const {
    Ptr parent;
    std::string resolved;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto rit = remap_.find(key);
      if (rit == remap_.end()) {
        auto it = storage_.find(key);
        return (it == storage_.end())
                   ? std::nullopt
                   : std::optional<BlackboardValue>(it->second);
      }
      if (rit->second.kind == ScopeBinding::Kind::Literal) {
        return BlackboardValue(rit->second.value);
      }
      parent = parent_;
      resolved = rit->second.value;
    }
    return parent ? parent->get(resolved) : std::nullopt;
  }

  bool contains(const std::string& key) const {
    Ptr parent;
    std::string resolved;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto rit = remap_.find(key);
      if (rit == remap_.end()) {
        return storage_.count(key) != 0;
      }
      if (rit->second.kind == ScopeBinding::Kind::Literal) {
        return true;
      }
      parent = parent_;
      resolved = rit->second.value;
    }
    return parent ? parent->contains(resolved) : false;
  }

  /// Clears only this scope's private entries (not parent scopes).
  void clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    storage_.clear();
  }

 private:
  mutable std::mutex mutex_;
  std::unordered_map<std::string, BlackboardValue> storage_;
  Ptr parent_;
  std::unordered_map<std::string, ScopeBinding> remap_;
};

}  // namespace actree

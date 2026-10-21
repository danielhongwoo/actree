#pragma once

#include <any>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace actree
{
/// A shared key/value store used for data flow between nodes.
/// Values are type-erased with std::any; typed access is done through ports
/// on TreeNode (getInput<T> / setOutput<T>).
class Blackboard
{
public:
  using Ptr = std::shared_ptr<Blackboard>;

  static Ptr create()
  {
    return std::make_shared<Blackboard>();
  }

  template <typename T>
  void set(const std::string& key, const T& value)
  {
    std::lock_guard<std::mutex> lock(mutex_);
    storage_[key] = std::any(value);
  }

  void setAny(const std::string& key, std::any value)
  {
    std::lock_guard<std::mutex> lock(mutex_);
    storage_[key] = std::move(value);
  }

  /// Returns a pointer to the stored value, or nullptr if the key is absent.
  const std::any* getAny(const std::string& key) const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = storage_.find(key);
    return (it == storage_.end()) ? nullptr : &it->second;
  }

  bool contains(const std::string& key) const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    return storage_.count(key) != 0;
  }

  void clear()
  {
    std::lock_guard<std::mutex> lock(mutex_);
    storage_.clear();
  }

private:
  mutable std::mutex mutex_;
  std::unordered_map<std::string, std::any> storage_;
};

}   // namespace actree

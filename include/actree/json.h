#pragma once

#include <map>
#include <string>
#include <vector>

#include "actree/result.h"

namespace actree
{
/// Minimal JSON value, sufficient for behavior-tree definitions.
/// No external dependency: parsed by parseJson() in json.cpp.
struct JsonValue
{
  enum class Type
  {
    Null,
    Bool,
    Number,
    String,
    Array,
    Object
  };

  Type type = Type::Null;
  bool boolean = false;
  double number = 0.0;
  std::string string;
  std::vector<JsonValue> array;
  std::map<std::string, JsonValue> object;

  bool isObject() const { return type == Type::Object; }
  bool isArray() const { return type == Type::Array; }
  bool isString() const { return type == Type::String; }

  /// Returns a pointer to the member, or nullptr if absent / not an object.
  const JsonValue* find(const std::string& key) const
  {
    if (type != Type::Object)
    {
      return nullptr;
    }
    auto it = object.find(key);
    return (it == object.end()) ? nullptr : &it->second;
  }
};

/// Parses JSON text. Returns an error Result on malformed input.
Result<JsonValue> parseJson(const std::string& text);

}   // namespace actree

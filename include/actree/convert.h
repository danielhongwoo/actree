#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>

#include "actree/status.h"

namespace actree {
/// Convert a textual port value into a concrete type T.
/// Specialize this for custom types that need to be read from string literals.
template <typename T>
inline T convertFromString(const std::string& str) {
  throw RuntimeError(
      "convertFromString() is not implemented for this type. "
      "Provide a specialization. Raw value: [" +
      str + "]");
}

namespace detail {
// The numeric conversions below must consume the whole string: std::sto*
// alone accepts a numeric prefix ("1.5" -> 1, "50ms" -> 50), which would turn
// a malformed port value into a plausible number instead of "not a number".
inline void requireWholeNumber(const std::string& str, std::size_t used) {
  if (used != str.size()) {
    throw RuntimeError("not a number: [" + str + "]");
  }
}
}  // namespace detail

template <>
inline std::string convertFromString<std::string>(const std::string& str) {
  return str;
}

template <>
inline int convertFromString<int>(const std::string& str) {
  std::size_t used = 0;
  const int value = std::stoi(str, &used);
  detail::requireWholeNumber(str, used);
  return value;
}

template <>
inline long convertFromString<long>(const std::string& str) {
  std::size_t used = 0;
  const long value = std::stol(str, &used);
  detail::requireWholeNumber(str, used);
  return value;
}

template <>
inline unsigned convertFromString<unsigned>(const std::string& str) {
  std::size_t used = 0;
  const auto value = static_cast<unsigned>(std::stoul(str, &used));
  detail::requireWholeNumber(str, used);
  return value;
}

template <>
inline unsigned long convertFromString<unsigned long>(const std::string& str) {
  std::size_t used = 0;
  const unsigned long value = std::stoul(str, &used);
  detail::requireWholeNumber(str, used);
  return value;
}

template <>
inline float convertFromString<float>(const std::string& str) {
  std::size_t used = 0;
  const float value = std::stof(str, &used);
  detail::requireWholeNumber(str, used);
  return value;
}

template <>
inline double convertFromString<double>(const std::string& str) {
  std::size_t used = 0;
  const double value = std::stod(str, &used);
  detail::requireWholeNumber(str, used);
  return value;
}

template <>
inline bool convertFromString<bool>(const std::string& str) {
  if (str == "true" || str == "1" || str == "TRUE" || str == "True") {
    return true;
  }
  if (str == "false" || str == "0" || str == "FALSE" || str == "False") {
    return false;
  }
  throw RuntimeError("convertFromString<bool>() failed to parse: [" + str +
                     "]");
}

}  // namespace actree

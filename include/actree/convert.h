#pragma once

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

template <>
inline std::string convertFromString<std::string>(const std::string& str) {
  return str;
}

template <>
inline int convertFromString<int>(const std::string& str) {
  return std::stoi(str);
}

template <>
inline long convertFromString<long>(const std::string& str) {
  return std::stol(str);
}

template <>
inline unsigned convertFromString<unsigned>(const std::string& str) {
  return static_cast<unsigned>(std::stoul(str));
}

template <>
inline unsigned long convertFromString<unsigned long>(const std::string& str) {
  return std::stoul(str);
}

template <>
inline float convertFromString<float>(const std::string& str) {
  return std::stof(str);
}

template <>
inline double convertFromString<double>(const std::string& str) {
  return std::stod(str);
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

#include "actree/json.h"

#include <cctype>
#include <cstdlib>

#include "actree/status.h"

namespace actree {
namespace {
class Parser {
 public:
  explicit Parser(const std::string& text) : text_(text) {}

  JsonValue parse() {
    skipWhitespace();
    JsonValue v = parseValue();
    skipWhitespace();
    if (pos_ != text_.size()) {
      fail("trailing characters after JSON value");
    }
    return v;
  }

 private:
  const std::string& text_;
  size_t pos_ = 0;

  [[noreturn]] void fail(const std::string& msg) {
    throw RuntimeError("JSON parse error at offset " + std::to_string(pos_) +
                       ": " + msg);
  }

  char peek() {
    if (pos_ >= text_.size()) {
      fail("unexpected end of input");
    }
    return text_[pos_];
  }

  char next() {
    char c = peek();
    ++pos_;
    return c;
  }

  void skipWhitespace() {
    while (pos_ < text_.size() &&
           (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\n' ||
            text_[pos_] == '\r')) {
      ++pos_;
    }
  }

  void expect(char c) {
    if (next() != c) {
      fail(std::string("expected '") + c + "'");
    }
  }

  JsonValue parseValue() {
    skipWhitespace();
    char c = peek();
    switch (c) {
      case '{':
        return parseObject();
      case '[':
        return parseArray();
      case '"':
        return parseString();
      case 't':
      case 'f':
        return parseBool();
      case 'n':
        return parseNull();
      default:
        return parseNumber();
    }
  }

  JsonValue parseObject() {
    JsonValue v;
    v.type = JsonValue::Type::Object;
    expect('{');
    skipWhitespace();
    if (peek() == '}') {
      ++pos_;
      return v;
    }
    while (true) {
      skipWhitespace();
      JsonValue key = parseString();
      skipWhitespace();
      expect(':');
      JsonValue value = parseValue();
      v.object[key.string] = std::move(value);
      skipWhitespace();
      char c = next();
      if (c == ',') {
        continue;
      }
      if (c == '}') {
        break;
      }
      fail("expected ',' or '}' in object");
    }
    return v;
  }

  JsonValue parseArray() {
    JsonValue v;
    v.type = JsonValue::Type::Array;
    expect('[');
    skipWhitespace();
    if (peek() == ']') {
      ++pos_;
      return v;
    }
    while (true) {
      v.array.push_back(parseValue());
      skipWhitespace();
      char c = next();
      if (c == ',') {
        continue;
      }
      if (c == ']') {
        break;
      }
      fail("expected ',' or ']' in array");
    }
    return v;
  }

  JsonValue parseString() {
    JsonValue v;
    v.type = JsonValue::Type::String;
    expect('"');
    std::string out;
    while (true) {
      char c = next();
      if (c == '"') {
        break;
      }
      if (c == '\\') {
        char esc = next();
        switch (esc) {
          case '"':
            out.push_back('"');
            break;
          case '\\':
            out.push_back('\\');
            break;
          case '/':
            out.push_back('/');
            break;
          case 'n':
            out.push_back('\n');
            break;
          case 't':
            out.push_back('\t');
            break;
          case 'r':
            out.push_back('\r');
            break;
          case 'b':
            out.push_back('\b');
            break;
          case 'f':
            out.push_back('\f');
            break;
          case 'u': {
            // Minimal: decode BMP code point to UTF-8.
            unsigned code = 0;
            for (int i = 0; i < 4; ++i) {
              char h = next();
              code <<= 4;
              if (h >= '0' && h <= '9')
                code |= static_cast<unsigned>(h - '0');
              else if (h >= 'a' && h <= 'f')
                code |= static_cast<unsigned>(h - 'a' + 10);
              else if (h >= 'A' && h <= 'F')
                code |= static_cast<unsigned>(h - 'A' + 10);
              else
                fail("invalid \\u escape");
            }
            appendUtf8(out, code);
            break;
          }
          default:
            fail("invalid escape sequence");
        }
      } else {
        out.push_back(c);
      }
    }
    v.string = std::move(out);
    return v;
  }

  static void appendUtf8(std::string& out, unsigned code) {
    if (code < 0x80) {
      out.push_back(static_cast<char>(code));
    } else if (code < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (code >> 6)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xE0 | (code >> 12)));
      out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
  }

  JsonValue parseBool() {
    JsonValue v;
    v.type = JsonValue::Type::Bool;
    if (text_.compare(pos_, 4, "true") == 0) {
      v.boolean = true;
      pos_ += 4;
    } else if (text_.compare(pos_, 5, "false") == 0) {
      v.boolean = false;
      pos_ += 5;
    } else {
      fail("invalid literal");
    }
    return v;
  }

  JsonValue parseNull() {
    JsonValue v;
    v.type = JsonValue::Type::Null;
    if (text_.compare(pos_, 4, "null") == 0) {
      pos_ += 4;
    } else {
      fail("invalid literal");
    }
    return v;
  }

  JsonValue parseNumber() {
    size_t start = pos_;
    if (peek() == '-') {
      ++pos_;
    }
    while (pos_ < text_.size() &&
           (std::isdigit(static_cast<unsigned char>(text_[pos_])) ||
            text_[pos_] == '.' || text_[pos_] == 'e' || text_[pos_] == 'E' ||
            text_[pos_] == '+' || text_[pos_] == '-')) {
      ++pos_;
    }
    if (pos_ == start) {
      fail("invalid number");
    }
    JsonValue v;
    v.type = JsonValue::Type::Number;
    v.number = std::strtod(text_.substr(start, pos_ - start).c_str(), nullptr);
    return v;
  }
};
}  // namespace

Result<JsonValue> parseJson(const std::string& text) {
  // The recursive parser uses an exception for control flow internally; it is
  // caught here so callers see a return-based Result (see
  // docs/coding-guidelines.md).
  try {
    return Parser(text).parse();
  } catch (const RuntimeError& e) {
    return Result<JsonValue>::failure(e.what());
  }
}

}  // namespace actree

#pragma once

#include <charconv>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace cutpoly::jsonio {

struct Json;
using JsonArray = std::vector<Json>;
using JsonObject = std::map<std::string, Json>;

struct Json {
  using Value = std::variant<std::nullptr_t, bool, std::int64_t, double,
                             std::string, JsonArray, JsonObject>;
  Value value;

  [[nodiscard]] const JsonObject& object() const {
    if (!std::holds_alternative<JsonObject>(value)) {
      throw std::invalid_argument("expected JSON object");
    }
    return std::get<JsonObject>(value);
  }
  [[nodiscard]] const JsonArray& array() const {
    if (!std::holds_alternative<JsonArray>(value)) {
      throw std::invalid_argument("expected JSON array");
    }
    return std::get<JsonArray>(value);
  }
  [[nodiscard]] const std::string& string() const {
    if (!std::holds_alternative<std::string>(value)) {
      throw std::invalid_argument("expected JSON string");
    }
    return std::get<std::string>(value);
  }
  [[nodiscard]] std::int64_t integer() const {
    if (!std::holds_alternative<std::int64_t>(value)) {
      throw std::invalid_argument("expected JSON integer");
    }
    return std::get<std::int64_t>(value);
  }
  [[nodiscard]] double decimal() const {
    if (!std::holds_alternative<double>(value)) {
      throw std::invalid_argument("expected JSON decimal");
    }
    return std::get<double>(value);
  }
  [[nodiscard]] bool boolean() const {
    if (!std::holds_alternative<bool>(value)) {
      throw std::invalid_argument("expected JSON boolean");
    }
    return std::get<bool>(value);
  }
  [[nodiscard]] bool isNull() const noexcept {
    return std::holds_alternative<std::nullptr_t>(value);
  }
};

class Parser {
 public:
  explicit Parser(const std::string& input) : input_(input) {}

  Json parse() {
    Json value = parseValue();
    whitespace();
    if (position_ != input_.size()) error("trailing characters");
    return value;
  }

 private:
  [[noreturn]] void error(const std::string& message) const {
    throw std::invalid_argument("JSON error at byte " + std::to_string(position_) +
                                ": " + message);
  }

  void whitespace() {
    while (position_ < input_.size() &&
           std::isspace(static_cast<unsigned char>(input_[position_]))) {
      ++position_;
    }
  }

  bool consume(char expected) {
    whitespace();
    if (position_ < input_.size() && input_[position_] == expected) {
      ++position_;
      return true;
    }
    return false;
  }

  Json parseValue() {
    whitespace();
    if (position_ >= input_.size()) error("unexpected end of input");
    switch (input_[position_]) {
      case '{':
        return Json{parseObject()};
      case '[':
        return Json{parseArray()};
      case '"':
        return Json{parseString()};
      case 't':
        literal("true");
        return Json{true};
      case 'f':
        literal("false");
        return Json{false};
      case 'n':
        literal("null");
        return Json{nullptr};
      default:
        if (input_[position_] == '-' ||
            std::isdigit(static_cast<unsigned char>(input_[position_]))) {
          return parseNumber();
        }
        error("unexpected token");
    }
  }

  void literal(const char* text) {
    while (*text != '\0') {
      if (position_ >= input_.size() || input_[position_] != *text) {
        error("invalid literal");
      }
      ++position_;
      ++text;
    }
  }

  JsonObject parseObject() {
    if (!consume('{')) error("expected object");
    JsonObject object;
    if (consume('}')) return object;
    while (true) {
      whitespace();
      if (position_ >= input_.size() || input_[position_] != '"') {
        error("expected object key");
      }
      std::string key = parseString();
      if (!consume(':')) error("expected ':'");
      if (!object.emplace(std::move(key), parseValue()).second) {
        error("duplicate object key");
      }
      if (consume('}')) break;
      if (!consume(',')) error("expected ',' or '}'");
    }
    return object;
  }

  JsonArray parseArray() {
    if (!consume('[')) error("expected array");
    JsonArray array;
    if (consume(']')) return array;
    while (true) {
      array.push_back(parseValue());
      if (consume(']')) break;
      if (!consume(',')) error("expected ',' or ']'");
    }
    return array;
  }

  std::string parseString() {
    if (!consume('"')) error("expected string");
    std::string output;
    while (position_ < input_.size()) {
      const char character = input_[position_++];
      if (character == '"') return output;
      if (static_cast<unsigned char>(character) < 0x20U) error("control byte in string");
      if (character != '\\') {
        output.push_back(character);
        continue;
      }
      if (position_ >= input_.size()) error("unfinished escape");
      const char escaped = input_[position_++];
      switch (escaped) {
        case '"': output.push_back('"'); break;
        case '\\': output.push_back('\\'); break;
        case '/': output.push_back('/'); break;
        case 'b': output.push_back('\b'); break;
        case 'f': output.push_back('\f'); break;
        case 'n': output.push_back('\n'); break;
        case 'r': output.push_back('\r'); break;
        case 't': output.push_back('\t'); break;
        default: error("unsupported string escape");
      }
    }
    error("unterminated string");
  }

  Json parseNumber() {
    const std::size_t start = position_;
    bool fractional = false;
    if (position_ < input_.size() && input_[position_] == '-') ++position_;
    if (position_ >= input_.size() ||
        !std::isdigit(static_cast<unsigned char>(input_[position_]))) {
      error("invalid number");
    }
    if (input_[position_] == '0') {
      ++position_;
    } else {
      while (position_ < input_.size() &&
             std::isdigit(static_cast<unsigned char>(input_[position_]))) {
        ++position_;
      }
    }
    if (position_ < input_.size() &&
        (input_[position_] == '.' || input_[position_] == 'e' ||
         input_[position_] == 'E')) {
      fractional = true;
    }
    if (fractional) {
      try {
        std::size_t consumed = 0;
        const double value = std::stod(input_.substr(start), &consumed);
        position_ = start + consumed;
        return Json{value};
      } catch (const std::exception&) {
        error("invalid decimal number");
      }
    }
    std::int64_t value{};
    const char* first = input_.data() + start;
    const char* last = input_.data() + position_;
    const auto conversion = std::from_chars(first, last, value);
    if (conversion.ec != std::errc{} || conversion.ptr != last) {
      error("integer is outside signed 64-bit range");
    }
    return Json{value};
  }

  const std::string& input_;
  std::size_t position_{};
};

}  // namespace cutpoly::jsonio

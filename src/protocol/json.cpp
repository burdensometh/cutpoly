#include "cutpoly/engine.hpp"

#include <charconv>
#include <cctype>
#include <iomanip>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <variant>

namespace cutpoly {
namespace {

struct Json;
using JsonArray = std::vector<Json>;
using JsonObject = std::map<std::string, Json>;

struct Json {
  using Value = std::variant<std::nullptr_t, bool, std::int64_t, std::string,
                             JsonArray, JsonObject>;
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
  [[nodiscard]] bool boolean() const {
    if (!std::holds_alternative<bool>(value)) {
      throw std::invalid_argument("expected JSON boolean");
    }
    return std::get<bool>(value);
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
        if (input_[position_] == '-' || std::isdigit(static_cast<unsigned char>(input_[position_]))) {
          return Json{parseInteger()};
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

  std::int64_t parseInteger() {
    const std::size_t start = position_;
    if (input_[position_] == '-') ++position_;
    if (position_ >= input_.size() ||
        !std::isdigit(static_cast<unsigned char>(input_[position_]))) {
      error("invalid integer");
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
      error("coordinates must be signed 64-bit integers");
    }
    std::int64_t value{};
    const char* first = input_.data() + start;
    const char* last = input_.data() + position_;
    const auto conversion = std::from_chars(first, last, value);
    if (conversion.ec != std::errc{} || conversion.ptr != last) {
      error("integer is outside signed 64-bit range");
    }
    return value;
  }

  const std::string& input_;
  std::size_t position_{};
};

const Json& required(const JsonObject& object, const std::string& key) {
  const auto found = object.find(key);
  if (found == object.end()) throw std::invalid_argument("missing JSON field: " + key);
  return found->second;
}

Layer parseLayer(const Json& value, const std::string& name) {
  const auto& object = value.object();
  Layer layer;
  layer.fill_rule = parseFillRule(required(object, "fill_rule").string());
  const auto& rings = required(object, "rings").array();
  for (std::size_t ring_index = 0; ring_index < rings.size(); ++ring_index) {
    IntRing ring;
    for (const auto& point_value : rings[ring_index].array()) {
      const auto& coordinates = point_value.array();
      if (coordinates.size() != 2) {
        throw std::invalid_argument(name + " point must contain exactly x and y");
      }
      ring.push_back({coordinates[0].integer(), coordinates[1].integer()});
    }
    if (ring.size() > 1 && ring.front() == ring.back()) ring.pop_back();
    layer.rings.push_back(std::move(ring));
  }
  return layer;
}

std::string escape(const std::string& value) {
  std::string output;
  output.reserve(value.size() + 2);
  for (const char character : value) {
    switch (character) {
      case '"': output += "\\\""; break;
      case '\\': output += "\\\\"; break;
      case '\n': output += "\\n"; break;
      case '\r': output += "\\r"; break;
      case '\t': output += "\\t"; break;
      default: output.push_back(character); break;
    }
  }
  return output;
}

std::string indent(bool pretty, int depth) {
  return pretty ? std::string(static_cast<std::size_t>(depth) * 2, ' ') : "";
}

std::string newline(bool pretty) { return pretty ? "\n" : ""; }

std::string separator(bool pretty) { return pretty ? ": " : ":"; }

std::string layerToJson(const Layer& layer, bool pretty, int depth) {
  std::ostringstream out;
  out << "{" << newline(pretty);
  out << indent(pretty, depth + 1) << "\"fill_rule\"" << separator(pretty)
      << "\"" << toString(layer.fill_rule) << "\"," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"rings\"" << separator(pretty) << "[";
  if (!layer.rings.empty()) out << newline(pretty);
  for (std::size_t i = 0; i < layer.rings.size(); ++i) {
    out << indent(pretty, depth + 2) << "[";
    for (std::size_t j = 0; j < layer.rings[i].size(); ++j) {
      if (j != 0) out << "," << (pretty ? " " : "");
      out << "[" << layer.rings[i][j].x << "," << (pretty ? " " : "")
          << layer.rings[i][j].y << "]";
    }
    out << "]";
    if (i + 1 != layer.rings.size()) out << ",";
    out << newline(pretty);
  }
  out << indent(pretty, depth + 1) << "]" << newline(pretty)
      << indent(pretty, depth) << "}";
  return out.str();
}

std::string decimal(const Rational& value) {
  std::ostringstream out;
  out << std::setprecision(18) << value.toLongDouble();
  return out.str();
}

std::optional<std::int64_t> optionalInteger(const JsonObject& object,
                                            const std::string& key) {
  const auto found = object.find(key);
  if (found == object.end() || std::holds_alternative<std::nullptr_t>(found->second.value)) {
    return std::nullopt;
  }
  return found->second.integer();
}

Rational rationalFromString(const std::string& text, const std::string& what) {
  BigInt numerator;
  BigInt denominator = 1;
  const std::size_t slash = text.find('/');
  try {
    if (slash == std::string::npos) {
      numerator = BigInt(text);
    } else {
      numerator = BigInt(text.substr(0, slash));
      denominator = BigInt(text.substr(slash + 1));
    }
  } catch (const std::exception&) {
    throw std::invalid_argument("invalid exact rational for " + what + ": " + text);
  }
  return Rational(numerator, denominator);
}

}  // namespace

Request requestFromJson(const std::string& text) {
  const Json parsed = Parser(text).parse();
  const auto& object = parsed.object();
  Request request;
  request.operation = parseOperation(required(object, "operation").string());
  request.subject = parseLayer(required(object, "subject"), "subject");
  request.clip = parseLayer(required(object, "clip"), "clip");
  return request;
}

std::string requestToJson(const Request& request, bool pretty) {
  std::ostringstream out;
  out << "{" << newline(pretty)
      << indent(pretty, 1) << "\"version\"" << separator(pretty) << "2,"
      << newline(pretty)
      << indent(pretty, 1) << "\"operation\"" << separator(pretty) << "\""
      << toString(request.operation) << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"subject\"" << separator(pretty)
      << layerToJson(request.subject, pretty, 1) << "," << newline(pretty)
      << indent(pretty, 1) << "\"clip\"" << separator(pretty)
      << layerToJson(request.clip, pretty, 1) << newline(pretty) << "}";
  return out.str();
}

std::string resultToJson(const Result& result, bool pretty) {
  std::ostringstream out;
  out << "{" << newline(pretty)
      << indent(pretty, 1) << "\"version\"" << separator(pretty) << "3,"
      << newline(pretty)
      << indent(pretty, 1) << "\"operation\"" << separator(pretty) << "\""
      << toString(result.operation) << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"subject_fill\"" << separator(pretty) << "\""
      << toString(result.subject_fill) << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"clip_fill\"" << separator(pretty) << "\""
      << toString(result.clip_fill) << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"digest\"" << separator(pretty) << "\""
      << result.digest << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"receipts\"" << separator(pretty) << "[";
  for (std::size_t i = 0; i < result.receipts.size(); ++i) {
    if (i != 0) out << "," << (pretty ? " " : "");
    out << "\"" << escape(result.receipts[i]) << "\"";
  }
  out << "]," << newline(pretty)
      << indent(pretty, 1) << "\"statistics\"" << separator(pretty) << "{"
      << "\"input_rings\":" << result.statistics.input_rings << ","
      << "\"input_segments\":" << result.statistics.input_segments << ","
      << "\"candidate_pairs\":" << result.statistics.candidate_pairs << ","
      << "\"exact_intersections\":" << result.statistics.exact_intersections << ","
      << "\"atomic_edges\":" << result.statistics.atomic_edges << ","
      << "\"selected_edges\":" << result.statistics.selected_edges << ","
      << "\"output_rings\":" << result.statistics.output_rings << "},"
      << newline(pretty)
      << indent(pretty, 1) << "\"rings\"" << separator(pretty) << "[";
  if (!result.rings.empty()) out << newline(pretty);
  for (std::size_t i = 0; i < result.rings.size(); ++i) {
    const auto& ring = result.rings[i];
    out << indent(pretty, 2) << "{\"id\":\"" << escape(ring.id)
        << "\",\"hole\":" << (ring.hole ? "true" : "false")
        << ",\"parent\":";
    if (ring.parent.has_value()) out << *ring.parent;
    else out << "null";
    out << ",\"parent_id\":\"";
    if (ring.parent.has_value()) out << escape(result.rings[*ring.parent].id);
    out << "\",\"signed_double_area\":\"" << ring.signed_double_area.str()
        << "\",\"points\":[";
    for (std::size_t j = 0; j < ring.points.size(); ++j) {
      if (j != 0) out << ",";
      const auto& point = ring.points[j];
      out << "{\"decimal\":[" << decimal(point.x) << "," << decimal(point.y)
          << "],\"exact\":[\"" << point.x.str() << "\",\"" << point.y.str()
          << "\"]}";
    }
    out << "]}";
    if (i + 1 != result.rings.size()) out << ",";
    out << newline(pretty);
  }
  out << indent(pretty, 1) << "]," << newline(pretty)
      << indent(pretty, 1) << "\"contacts\"" << separator(pretty) << "[";
  for (std::size_t i = 0; i < result.contacts.size(); ++i) {
    if (i != 0) out << ",";
    const auto& contact = result.contacts[i];
    out << "{\"kind\":\"" << toString(contact.kind) << "\",\"point\":[\""
        << contact.point.x.str() << "\",\"" << contact.point.y.str() << "\"]";
    if (contact.overlap_end.has_value()) {
      out << ",\"overlap_end\":[\"" << contact.overlap_end->x.str() << "\",\""
          << contact.overlap_end->y.str() << "\"]";
    }
    out << "}";
  }
  out << "]" << newline(pretty) << "}";
  return out.str();
}

std::string verificationToJson(const VerificationReport& report, bool pretty) {
  std::ostringstream out;
  out << "{" << newline(pretty)
      << indent(pretty, 1) << "\"ok\"" << separator(pretty)
      << (report.ok ? "true" : "false") << "," << newline(pretty)
      << indent(pretty, 1) << "\"signed_double_area\"" << separator(pretty)
      << "\"" << report.signed_double_area.str() << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"absolute_area\"" << separator(pretty)
      << std::setprecision(18) << report.absolute_area << "," << newline(pretty)
      << indent(pretty, 1) << "\"grid_samples\"" << separator(pretty)
      << report.grid_samples << "," << newline(pretty)
      << indent(pretty, 1) << "\"grid_disagreements\"" << separator(pretty)
      << report.grid_disagreements << "," << newline(pretty)
      << indent(pretty, 1) << "\"issues\"" << separator(pretty) << "[";
  for (std::size_t i = 0; i < report.issues.size(); ++i) {
    if (i != 0) out << ",";
    out << "{\"code\":\"" << escape(report.issues[i].code)
        << "\",\"message\":\"" << escape(report.issues[i].message)
        << "\",\"ring\":";
    if (report.issues[i].ring.has_value()) out << *report.issues[i].ring;
    else out << "null";
    out << "}";
  }
  out << "]" << newline(pretty) << "}";
  return out.str();
}

Result resultFromJson(const std::string& text) {
  const Json parsed = Parser(text).parse();
  const auto& object = parsed.object();
  Result result;
  result.operation = parseOperation(required(object, "operation").string());
  result.subject_fill = parseFillRule(required(object, "subject_fill").string());
  result.clip_fill = parseFillRule(required(object, "clip_fill").string());
  result.digest = required(object, "digest").string();
  const auto& rings = required(object, "rings").array();
  for (const auto& ring_value : rings) {
    const auto& ring_object = ring_value.object();
    OutputRing ring;
    ring.hole = required(ring_object, "hole").boolean();
    ring.parent = optionalInteger(ring_object, "parent");
    ring.signed_double_area =
        rationalFromString(required(ring_object, "signed_double_area").string(),
                           "signed_double_area");
    const auto& id = ring_object.find("id");
    if (id != ring_object.end()) ring.id = id->second.string();
    const auto& points = required(ring_object, "points").array();
    for (const auto& point_value : points) {
      const auto& point_object = point_value.object();
      const auto& exact = required(point_object, "exact").array();
      if (exact.size() != 2) {
        throw std::invalid_argument("exact point must contain two rationals");
      }
      ring.points.push_back(
          {rationalFromString(exact[0].string(), "x"),
           rationalFromString(exact[1].string(), "y")});
    }
    if (ring.id.empty()) ring.id = ringIdentity(ring.points);
    result.rings.push_back(std::move(ring));
  }
  result.statistics.output_rings = result.rings.size();
  return result;
}

std::optional<std::size_t> findRingById(const Result& result,
                                        const std::string& id) {
  for (std::size_t i = 0; i < result.rings.size(); ++i) {
    if (result.rings[i].id == id) return i;
  }
  return std::nullopt;
}

const OutputRing* ringById(const Result& result, const std::string& id) {
  const auto index = findRingById(result, id);
  if (!index.has_value()) return nullptr;
  return &result.rings[*index];
}

}  // namespace cutpoly

#include "cutpoly/engine.hpp"

#include "internal.hpp"

#include <charconv>
#include <cctype>
#include <iomanip>
#include <map>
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

Block parseBlock(const Json& value, const std::string& name) {
  const auto& object = value.object();
  Block block;
  block.fill_rule = parseFillRule(required(object, "fill_rule").string());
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
    block.rings.push_back(std::move(ring));
  }
  return block;
}

Layer parseLayer(const Json& value, const std::string& name) {
  const auto& object = value.object();
  Layer layer;
  const auto blocks = object.find("blocks");
  if (blocks != object.end()) {
    if (object.find("fill_rule") != object.end() ||
        object.find("rings") != object.end()) {
      throw std::invalid_argument(name +
                                  " must not mix blocks with fill_rule/rings");
    }
    for (const auto& block_value : blocks->second.array()) {
      layer.blocks.push_back(parseBlock(block_value, name + " block"));
    }
    return layer;
  }
  // Legacy single-block shape: one fill rule applies to all rings.
  layer.blocks.push_back(parseBlock(value, name));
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

std::string blockToJson(const Block& block, bool pretty, int depth) {
  std::ostringstream out;
  out << "{" << newline(pretty);
  out << indent(pretty, depth + 1) << "\"fill_rule\"" << separator(pretty)
      << "\"" << toString(block.fill_rule) << "\"," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"rings\"" << separator(pretty) << "[";
  if (!block.rings.empty()) out << newline(pretty);
  for (std::size_t i = 0; i < block.rings.size(); ++i) {
    out << indent(pretty, depth + 2) << "[";
    for (std::size_t j = 0; j < block.rings[i].size(); ++j) {
      if (j != 0) out << "," << (pretty ? " " : "");
      out << "[" << block.rings[i][j].x << "," << (pretty ? " " : "")
          << block.rings[i][j].y << "]";
    }
    out << "]";
    if (i + 1 != block.rings.size()) out << ",";
    out << newline(pretty);
  }
  out << indent(pretty, depth + 1) << "]" << newline(pretty)
      << indent(pretty, depth) << "}";
  return out.str();
}

std::string layerToJson(const Layer& layer, bool pretty, int depth) {
  // Single-block (and empty) layers keep the legacy fill_rule/rings shape so
  // old snapshots serialize identically; only genuinely multi-block layers
  // use the blocks array.
  if (layer.blocks.size() <= 1) {
    const Block fallback{};
    return blockToJson(layer.blocks.empty() ? fallback : layer.blocks.front(),
                       pretty, depth);
  }
  std::ostringstream out;
  out << "{" << newline(pretty);
  out << indent(pretty, depth + 1) << "\"blocks\"" << separator(pretty) << "["
      << newline(pretty);
  for (std::size_t i = 0; i < layer.blocks.size(); ++i) {
    out << indent(pretty, depth + 2)
        << blockToJson(layer.blocks[i], pretty, depth + 2);
    if (i + 1 != layer.blocks.size()) out << ",";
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
  const auto fill_summary = [](const std::vector<FillRule>& block_fills,
                               FillRule fallback) {
    return block_fills.empty() ? toString(fallback)
                               : internal::fillSummary(block_fills);
  };
  const auto emit_block_fills = [&](std::ostringstream& out,
                                    const char* key,
                                    const std::vector<FillRule>& block_fills) {
    if (block_fills.size() <= 1) return;
    out << indent(pretty, 1) << "\"" << key << "\"" << separator(pretty) << "[";
    for (std::size_t i = 0; i < block_fills.size(); ++i) {
      if (i != 0) out << "," << (pretty ? " " : "");
      out << "\"" << toString(block_fills[i]) << "\"";
    }
    out << "]," << newline(pretty);
  };
  std::ostringstream out;
  out << "{" << newline(pretty)
      << indent(pretty, 1) << "\"version\"" << separator(pretty) << "2,"
      << newline(pretty)
      << indent(pretty, 1) << "\"operation\"" << separator(pretty) << "\""
      << toString(result.operation) << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"subject_fill\"" << separator(pretty) << "\""
      << fill_summary(result.subject_block_fills, result.subject_fill) << "\","
      << newline(pretty);
  emit_block_fills(out, "subject_block_fills", result.subject_block_fills);
  out << indent(pretty, 1) << "\"clip_fill\"" << separator(pretty) << "\""
      << fill_summary(result.clip_block_fills, result.clip_fill) << "\","
      << newline(pretty);
  emit_block_fills(out, "clip_block_fills", result.clip_block_fills);
  out << indent(pretty, 1) << "\"digest\"" << separator(pretty) << "\""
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
    out << indent(pretty, 2) << "{\"hole\":" << (ring.hole ? "true" : "false")
        << ",\"parent\":";
    if (ring.parent.has_value()) out << *ring.parent;
    else out << "null";
    out << ",\"signed_double_area\":\"" << ring.signed_double_area.str()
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

}  // namespace cutpoly

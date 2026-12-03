#include "cutpoly/engine.hpp"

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

// A numeric token that is not a signed 64-bit integer (decimal or exponent
// form). Ring coordinates reject it via integer(); projection rationals parse
// it exactly through Rational::parseText instead of losing precision to double.
struct JsonRawNumber {
  std::string text;
};

struct Json {
  using Value = std::variant<std::nullptr_t, bool, std::int64_t, std::string,
                             JsonRawNumber, JsonArray, JsonObject>;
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
    if (position_ < input_.size() && input_[position_] == '-') ++position_;
    if (position_ >= input_.size() ||
        !std::isdigit(static_cast<unsigned char>(input_[position_]))) {
      error("invalid number");
    }
    while (position_ < input_.size() &&
           std::isdigit(static_cast<unsigned char>(input_[position_]))) {
      ++position_;
    }
    bool exact_text = false;
    if (position_ < input_.size() && input_[position_] == '.') {
      exact_text = true;
      ++position_;
      if (position_ >= input_.size() ||
          !std::isdigit(static_cast<unsigned char>(input_[position_]))) {
        error("invalid number");
      }
      while (position_ < input_.size() &&
             std::isdigit(static_cast<unsigned char>(input_[position_]))) {
        ++position_;
      }
    }
    if (position_ < input_.size() &&
        (input_[position_] == 'e' || input_[position_] == 'E')) {
      exact_text = true;
      ++position_;
      if (position_ < input_.size() &&
          (input_[position_] == '+' || input_[position_] == '-')) {
        ++position_;
      }
      if (position_ >= input_.size() ||
          !std::isdigit(static_cast<unsigned char>(input_[position_]))) {
        error("invalid number");
      }
      while (position_ < input_.size() &&
             std::isdigit(static_cast<unsigned char>(input_[position_]))) {
        ++position_;
      }
    }
    const std::string token = input_.substr(start, position_ - start);
    if (exact_text) return Json{JsonRawNumber{token}};
    std::int64_t value{};
    const char* first = token.data();
    const char* last = token.data() + token.size();
    const auto conversion = std::from_chars(first, last, value);
    if (conversion.ec != std::errc{} || conversion.ptr != last) {
      error("integer is outside signed 64-bit range");
    }
    return Json{value};
  }

  const std::string& input_;
  std::size_t position_{};
};

const Json& required(const JsonObject& object, const std::string& key) {
  const auto found = object.find(key);
  if (found == object.end()) throw std::invalid_argument("missing JSON field: " + key);
  return found->second;
}

std::string indent(bool pretty, int depth) {
  return pretty ? std::string(static_cast<std::size_t>(depth) * 2, ' ') : "";
}

std::string newline(bool pretty) { return pretty ? "\n" : ""; }

std::string separator(bool pretty) { return pretty ? ": " : ":"; }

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

const Json* findKey(const JsonObject& object,
                    std::initializer_list<const char*> keys) {
  for (const char* key : keys) {
    auto found = object.find(key);
    if (found != object.end()) return &found->second;
  }
  return nullptr;
}

BigInt parseBigIntText(const std::string& raw, const std::string& context) {
  std::string text = raw;
  std::size_t begin = 0;
  while (begin < text.size() &&
         std::isspace(static_cast<unsigned char>(text[begin]))) {
    ++begin;
  }
  std::size_t end = text.size();
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  std::size_t position = begin;
  bool negative = false;
  if (position < end && (text[position] == '-' || text[position] == '+')) {
    negative = text[position] == '-';
    ++position;
  }
  if (position >= end ||
      !std::isdigit(static_cast<unsigned char>(text[position]))) {
    throw std::invalid_argument(context + " is not an integer: " + raw);
  }
  BigInt value = 0;
  for (; position < end; ++position) {
    if (!std::isdigit(static_cast<unsigned char>(text[position]))) {
      throw std::invalid_argument(context + " is not an integer: " + raw);
    }
    value *= 10;
    value += text[position] - '0';
  }
  return negative ? -value : value;
}

BigInt bigIntFromJsonScalar(const Json& value, const std::string& context) {
  if (const auto* integer = std::get_if<std::int64_t>(&value.value)) {
    return BigInt(*integer);
  }
  if (const auto* text = std::get_if<std::string>(&value.value)) {
    return parseBigIntText(*text, context);
  }
  throw std::invalid_argument(context + " must be an integer");
}

// Accepts every exact rational spelling used by projection requests:
// JSON integer, "n/d" or decimal/exponent string, a raw JSON decimal number,
// a [numerator, denominator] array, or a {numerator, denominator} object
// (with num/den aliases).
Rational rationalFromJson(const Json& value, const std::string& context) {
  if (const auto* integer = std::get_if<std::int64_t>(&value.value)) {
    return Rational(*integer);
  }
  if (const auto* text = std::get_if<std::string>(&value.value)) {
    return Rational::parseText(*text);
  }
  if (const auto* raw = std::get_if<JsonRawNumber>(&value.value)) {
    return Rational::parseText(raw->text);
  }
  if (const auto* array = std::get_if<JsonArray>(&value.value)) {
    if (array->empty() || array->size() > 2) {
      throw std::invalid_argument(context +
                                  " array must be [numerator] or "
                                  "[numerator, denominator]");
    }
    const BigInt numerator = bigIntFromJsonScalar((*array)[0], context);
    const BigInt denominator =
        array->size() == 2 ? bigIntFromJsonScalar((*array)[1], context)
                            : BigInt(1);
    return Rational(numerator, denominator);
  }
  if (const auto* object = std::get_if<JsonObject>(&value.value)) {
    const Json* numerator =
        findKey(*object, {"numerator", "num", "n"});
    if (numerator == nullptr) {
      throw std::invalid_argument(context +
                                  " rational object requires a numerator");
    }
    const Json* denominator = findKey(*object, {"denominator", "den", "d"});
    const BigInt num = bigIntFromJsonScalar(*numerator, context + ".numerator");
    const BigInt den =
        denominator != nullptr
            ? bigIntFromJsonScalar(*denominator, context + ".denominator")
            : BigInt(1);
    return Rational(num, den);
  }
  throw std::invalid_argument(context + " must be a rational number");
}

ProjectionLayer layerNameFromJson(const Json& value,
                                  const std::string& context) {
  if (const auto* integer = std::get_if<std::int64_t>(&value.value)) {
    if (*integer == 0) return ProjectionLayer::Subject;
    if (*integer == 1) return ProjectionLayer::Clip;
    throw std::invalid_argument(context + " must name subject (0) or clip (1)");
  }
  std::string text = value.string();
  for (char& character : text) {
    character = static_cast<char>(std::tolower(
        static_cast<unsigned char>(character)));
  }
  if (text == "subject" || text == "subject_layer" ||
      text == "subject-layer" || text == "s" || text == "0") {
    return ProjectionLayer::Subject;
  }
  if (text == "clip" || text == "clip_layer" || text == "clip-layer" ||
      text == "c" || text == "1") {
    return ProjectionLayer::Clip;
  }
  throw std::invalid_argument(context + " must be \"subject\" or \"clip\"");
}

std::pair<Rational, Rational> translationFromJson(const Json& value,
                                                   const std::string& context) {
  if (const auto* array = std::get_if<JsonArray>(&value.value)) {
    if (array->size() != 2) {
      throw std::invalid_argument(context + " must be an [x, y] pair");
    }
    return {rationalFromJson((*array)[0], context + ".x"),
            rationalFromJson((*array)[1], context + ".y")};
  }
  const JsonObject& object = value.object();
  const Json* x_value =
      findKey(object, {"x", "dx", "x_offset", "offset_x", "translate_x"});
  const Json* y_value =
      findKey(object, {"y", "dy", "y_offset", "offset_y", "translate_y"});
  return {x_value != nullptr ? rationalFromJson(*x_value, context + ".x")
                             : Rational(0),
          y_value != nullptr ? rationalFromJson(*y_value, context + ".y")
                             : Rational(0)};
}

// Parses one projection block. When read_layer_keys is false (projection
// nested inside a layer object) the owning layer is the source. When true,
// the block may name its source via layer/source/from or its destination via
// onto/target; with neither, clip is the default projected layer.
Projection projectionFromBlock(const Json& value,
                               ProjectionLayer fallback_source,
                               bool read_layer_keys) {
  const JsonObject& object = value.object();
  Projection projection;
  projection.source = fallback_source;

  if (read_layer_keys) {
    bool source_named = false;
    if (const Json* source =
            findKey(object, {"layer", "source", "source_layer", "from", "src",
                             "apply_to", "project"})) {
      projection.source = layerNameFromJson(*source, "projection.layer");
      source_named = true;
    }
    if (const Json* target =
            findKey(object, {"onto", "target", "target_layer", "destination",
                             "to", "frame"})) {
      const ProjectionLayer target_layer =
          layerNameFromJson(*target, "projection.target");
      const ProjectionLayer derived_source =
          target_layer == ProjectionLayer::Subject ? ProjectionLayer::Clip
                                                   : ProjectionLayer::Subject;
      if (source_named && projection.source != derived_source) {
        throw std::invalid_argument(
            "projection source and target layer disagree");
      }
      projection.source = derived_source;
    }
  }

  if (const Json* scale =
          findKey(object, {"scale", "scale_ratio", "ratio", "scale_factor",
                           "factor"})) {
    projection.scale = rationalFromJson(*scale, "projection.scale");
  }
  if (projection.scale.isZero()) {
    // Zero scale must reject the whole request, not collapse a layer silently.
    throw std::invalid_argument(
        "projection scale must be a non-zero rational ratio");
  }

  if (const Json* translate =
          findKey(object, {"translate", "translation", "offset", "shift",
                           "origin_offset"})) {
    const auto [tx, ty] = translationFromJson(*translate, "projection.translate");
    projection.translate_x = tx;
    projection.translate_y = ty;
  }
  if (const Json* tx = findKey(object, {"translate_x", "tx", "offset_x",
                                        "shift_x"})) {
    projection.translate_x = rationalFromJson(*tx, "projection.translate_x");
  }
  if (const Json* ty = findKey(object, {"translate_y", "ty", "offset_y",
                                        "shift_y"})) {
    projection.translate_y = rationalFromJson(*ty, "projection.translate_y");
  }
  return projection;
}

std::optional<Projection> projectionFromTopLevel(const Json& value) {
  if (std::holds_alternative<std::nullptr_t>(value.value)) return std::nullopt;
  const JsonObject& object = value.object();
  const bool looks_like_block =
      findKey(object,
              {"scale", "scale_ratio", "ratio", "scale_factor", "factor",
               "translate", "translation", "offset", "shift", "layer",
               "source", "target", "onto"}) != nullptr;
  if (looks_like_block) {
    return projectionFromBlock(value, ProjectionLayer::Clip, true);
  }
  // Layer-keyed map form: {"projection": {"clip": {...}}} or
  // {"transform": {"subject": {...}}}.
  if (const Json* subject_block = findKey(object, {"subject"})) {
    if (std::holds_alternative<JsonObject>(subject_block->value)) {
      return projectionFromBlock(*subject_block, ProjectionLayer::Subject, false);
    }
  }
  if (const Json* clip_block = findKey(object, {"clip"})) {
    if (std::holds_alternative<JsonObject>(clip_block->value)) {
      return projectionFromBlock(*clip_block, ProjectionLayer::Clip, false);
    }
  }
  // Unknown shape: treat the object itself as a block with defaults.
  return projectionFromBlock(value, ProjectionLayer::Clip, true);
}

std::optional<Projection> nestedLayerProjection(const Json& layer_value,
                                                 ProjectionLayer owner) {
  const JsonObject& object = layer_value.object();
  const Json* block = findKey(object, {"projection", "transform"});
  if (block == nullptr ||
      std::holds_alternative<std::nullptr_t>(block->value)) {
    return std::nullopt;
  }
  return projectionFromBlock(*block, owner, false);
}

std::string rationalObjectJson(const Rational& value, bool pretty, int depth) {
  std::ostringstream out;
  out << "{" << newline(pretty)
      << indent(pretty, depth + 1) << "\"numerator\"" << separator(pretty)
      << "\"" << value.numerator().convert_to<std::string>() << "\","
      << newline(pretty)
      << indent(pretty, depth + 1) << "\"denominator\"" << separator(pretty)
      << "\"" << value.denominator().convert_to<std::string>() << "\""
      << newline(pretty)
      << indent(pretty, depth) << "}";
  return out.str();
}

std::string projectionObjectJson(const Projection& projection, bool pretty,
                                int depth) {
  const std::string source = toString(projection.source);
  const std::string target =
      toString(projection.source == ProjectionLayer::Subject
                   ? ProjectionLayer::Clip
                   : ProjectionLayer::Subject);
  std::vector<std::string> fields;
  auto add_field = [&](const std::string& key, const std::string& value_json) {
    std::ostringstream field;
    field << indent(pretty, depth + 1) << "\"" << key << "\""
          << separator(pretty) << value_json;
    fields.push_back(field.str());
  };

  add_field("active", "true");
  add_field("source_layer", "\"" + source + "\"");
  add_field("target_layer", "\"" + target + "\"");
  // Redundant aliases make the persisted descriptor self-explanatory to
  // consumers that only know the short schema names.
  add_field("layer", "\"" + source + "\"");
  add_field("source", "\"" + source + "\"");
  add_field("scale", "\"" + projection.scale.str() + "\"");
  add_field("scale_exact", rationalObjectJson(projection.scale, pretty, depth + 1));
  {
    std::ostringstream translate_array;
    translate_array << "[\"" << projection.translate_x.str() << "\","
                    << (pretty ? " " : "") << "\"" << projection.translate_y.str()
                    << "\"]";
    add_field("translate", translate_array.str());
  }
  {
    std::ostringstream translate_object;
    translate_object << "{\"x\"" << separator(pretty) << "\""
                     << projection.translate_x.str() << "\","
                     << (pretty ? " " : "") << "\"y\"" << separator(pretty)
                     << "\"" << projection.translate_y.str() << "\"}";
    add_field("translation", translate_object.str());
  }
  add_field("translate_x_exact",
            rationalObjectJson(projection.translate_x, pretty, depth + 1));
  add_field("translate_y_exact",
            rationalObjectJson(projection.translate_y, pretty, depth + 1));

  std::ostringstream out;
  out << "{" << newline(pretty);
  for (std::size_t i = 0; i < fields.size(); ++i) {
    out << fields[i];
    if (i + 1 != fields.size()) out << ",";
    out << newline(pretty);
  }
  out << indent(pretty, depth) << "}";
  return out.str();
}

std::string inactiveProjectionJson(bool pretty, int depth) {
  std::vector<std::string> fields = {
      indent(pretty, depth + 1) + "\"active\"" + separator(pretty) + "false",
      indent(pretty, depth + 1) + "\"source_layer\"" + separator(pretty) +
          "null",
      indent(pretty, depth + 1) + "\"target_layer\"" + separator(pretty) +
          "null"};
  std::ostringstream out;
  out << "{" << newline(pretty);
  for (std::size_t i = 0; i < fields.size(); ++i) {
    out << fields[i];
    if (i + 1 != fields.size()) out << ",";
    out << newline(pretty);
  }
  out << indent(pretty, depth) << "}";
  return out.str();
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

}  // namespace

Request requestFromJson(const std::string& text) {
  const Json parsed = Parser(text).parse();
  const auto& object = parsed.object();
  Request request;
  request.operation = parseOperation(required(object, "operation").string());
  const Json& subject_json = required(object, "subject");
  const Json& clip_json = required(object, "clip");
  request.subject = parseLayer(subject_json, "subject");
  request.clip = parseLayer(clip_json, "clip");

  std::optional<Projection> top_level;
  if (const Json* projection_value =
          findKey(object, {"projection", "transform", "coordinate_projection",
                           "coordinate_transform", "geo_projection"})) {
    top_level = projectionFromTopLevel(*projection_value);
  }
  const std::optional<Projection> nested_subject =
      nestedLayerProjection(subject_json, ProjectionLayer::Subject);
  const std::optional<Projection> nested_clip =
      nestedLayerProjection(clip_json, ProjectionLayer::Clip);

  if (nested_subject.has_value() && nested_clip.has_value()) {
    throw std::invalid_argument(
        "only one layer may carry a coordinate projection");
  }
  if (top_level.has_value() &&
      (nested_subject.has_value() || nested_clip.has_value())) {
    throw std::invalid_argument(
        "projection is declared both at request level and inside a layer");
  }
  if (top_level.has_value()) {
    request.projection = top_level;
  } else if (nested_subject.has_value()) {
    request.projection = nested_subject;
  } else if (nested_clip.has_value()) {
    request.projection = nested_clip;
  }
  return request;
}

std::string projectionToJson(const std::optional<Projection>& projection,
                            bool pretty) {
  if (projection.has_value()) {
    return projectionObjectJson(*projection, pretty, 0);
  }
  return inactiveProjectionJson(pretty, 0);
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
      << layerToJson(request.clip, pretty, 1);
  if (request.projection.has_value()) {
    out << "," << newline(pretty)
        << indent(pretty, 1) << "\"projection\"" << separator(pretty)
        << projectionObjectJson(*request.projection, pretty, 1);
  }
  out << newline(pretty) << "}";
  return out.str();
}

std::string resultToJson(const Result& result, bool pretty) {
  std::ostringstream out;
  out << "{" << newline(pretty)
      << indent(pretty, 1) << "\"version\"" << separator(pretty) << "2,"
      << newline(pretty)
      << indent(pretty, 1) << "\"operation\"" << separator(pretty) << "\""
      << toString(result.operation) << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"subject_fill\"" << separator(pretty) << "\""
      << toString(result.subject_fill) << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"clip_fill\"" << separator(pretty) << "\""
      << toString(result.clip_fill) << "\"," << newline(pretty)
      << indent(pretty, 1) << "\"projection\"" << separator(pretty)
      << (result.projection.has_value()
              ? projectionObjectJson(*result.projection, pretty, 1)
              : inactiveProjectionJson(pretty, 1))
      << "," << newline(pretty)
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

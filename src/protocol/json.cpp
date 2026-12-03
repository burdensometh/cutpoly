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

std::string exactPointJson(const RationalPoint& point) {
  std::ostringstream out;
  out << "[\"" << point.x.str() << "\",\"" << point.y.str() << "\"]";
  return out.str();
}

std::string sourceEdgeRefToJson(const SourceEdgeRef& ref, bool pretty, int depth) {
  std::ostringstream out;
  out << "{" << newline(pretty);
  out << indent(pretty, depth + 1) << "\"layer\":" << ref.layer << ","
      << newline(pretty);
  out << indent(pretty, depth + 1) << "\"layer_name\":\""
      << (ref.layer == 0 ? "subject" : "clip") << "\"," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"ring\":" << ref.ring << ","
      << newline(pretty);
  out << indent(pretty, depth + 1) << "\"edge\":" << ref.edge << ","
      << newline(pretty);
  out << indent(pretty, depth + 1) << "\"a\":[" << ref.a.x << ","
      << (pretty ? " " : "") << ref.a.y << "]," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"b\":[" << ref.b.x << ","
      << (pretty ? " " : "") << ref.b.y << "]," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"contact_t\":[\""
      << ref.contact_t.str() << "\"]," << newline(pretty);
  const char* contact_at = ref.contact_at_a   ? "a"
                           : ref.contact_at_b ? "b"
                                              : "interior";
  out << indent(pretty, depth + 1) << "\"contact_at\":\"" << contact_at
      << "\"," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"contact_at_a\":"
      << (ref.contact_at_a ? "true" : "false") << "," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"contact_at_b\":"
      << (ref.contact_at_b ? "true" : "false") << "," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"contact_interior\":"
      << (ref.contact_interior ? "true" : "false") << "," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"survives_at_contact\":"
      << (ref.survives_at_contact ? "true" : "false") << newline(pretty);
  out << indent(pretty, depth) << "}";
  return out.str();
}

std::string witnessToJson(const TContactWitness& witness, bool pretty,
                          int depth) {
  std::ostringstream out;
  out << "{" << newline(pretty);
  out << indent(pretty, depth + 1) << "\"key\":\""
      << escape(witness.key) << "\"," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"point\":"
      << exactPointJson(witness.point) << "," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"hit_edge\":"
      << sourceEdgeRefToJson(witness.hit_edge, pretty, depth + 1) << ","
      << newline(pretty);
  out << indent(pretty, depth + 1) << "\"terminating_edge\":"
      << sourceEdgeRefToJson(witness.terminating_edge, pretty, depth + 1)
      << "," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"on_result_edge\":"
      << (witness.on_result_edge ? "true" : "false") << "," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"visible\":"
      << (witness.on_result_edge ? "true" : "false") << "," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"status\":\""
      << (witness.on_result_edge ? "visible_result_edge"
                                 : "canceled_input_edge")
      << "\"," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"result_ring\":";
  if (witness.result_edge.has_value()) {
    out << witness.result_edge->ring;
  } else {
    out << "null";
  }
  out << "," << newline(pretty);
  out << indent(pretty, depth + 1) << "\"result_edge\":";
  if (witness.result_edge.has_value()) {
    out << witness.result_edge->edge;
  } else {
    out << "null";
  }
  out << newline(pretty) << indent(pretty, depth) << "}";
  return out.str();
}

void writeWitnessesArray(std::ostream& out,
                         const std::vector<TContactWitness>& witnesses,
                         bool pretty, int array_indent) {
  out << "[";
  for (std::size_t i = 0; i < witnesses.size(); ++i) {
    if (pretty) out << "\n" << indent(pretty, array_indent + 1);
    out << witnessToJson(witnesses[i], pretty, array_indent + 1);
    if (i + 1 != witnesses.size()) out << ",";
  }
  if (pretty && !witnesses.empty()) out << "\n" << indent(pretty, array_indent);
  out << "]";
}

Rational parseRationalText(const std::string& text) {
  const std::size_t slash = text.find('/');
  if (slash == std::string::npos) {
    BigInt value;
    std::istringstream stream(text);
    stream >> value;
    return Rational(std::move(value), BigInt(1));
  }
  BigInt numerator;
  BigInt denominator;
  std::istringstream numerator_stream(text.substr(0, slash));
  std::istringstream denominator_stream(text.substr(slash + 1));
  numerator_stream >> numerator;
  denominator_stream >> denominator;
  return Rational(std::move(numerator), std::move(denominator));
}

RationalPoint parseExactPoint(const Json& value) {
  const auto& coordinates = value.array();
  if (coordinates.size() != 2) {
    throw std::invalid_argument("exact point must contain x and y");
  }
  return {parseRationalText(coordinates[0].string()),
          parseRationalText(coordinates[1].string())};
}

bool jsonBool(const Json& value) {
  return std::holds_alternative<bool>(value.value) &&
         std::get<bool>(value.value);
}

SourceEdgeRef parseSourceEdgeRef(const Json& value) {
  const auto& object = value.object();
  SourceEdgeRef ref;
  ref.layer = static_cast<std::size_t>(required(object, "layer").integer());
  ref.ring = static_cast<std::size_t>(required(object, "ring").integer());
  ref.edge = static_cast<std::size_t>(required(object, "edge").integer());
  const auto& a = required(object, "a").array();
  const auto& b = required(object, "b").array();
  ref.a = {a[0].integer(), a[1].integer()};
  ref.b = {b[0].integer(), b[1].integer()};
  ref.contact_t =
      parseRationalText(required(object, "contact_t").array()[0].string());
  ref.contact_at_a = jsonBool(required(object, "contact_at_a"));
  ref.contact_at_b = jsonBool(required(object, "contact_at_b"));
  ref.contact_interior = jsonBool(required(object, "contact_interior"));
  ref.survives_at_contact = jsonBool(required(object, "survives_at_contact"));
  return ref;
}

TContactWitness parseWitness(const Json& value) {
  const auto& object = value.object();
  TContactWitness witness;
  witness.key = required(object, "key").string();
  witness.point = parseExactPoint(required(object, "point"));
  witness.hit_edge = parseSourceEdgeRef(required(object, "hit_edge"));
  witness.terminating_edge =
      parseSourceEdgeRef(required(object, "terminating_edge"));
  witness.on_result_edge = jsonBool(required(object, "on_result_edge"));
  const Json& result_ring = required(object, "result_ring");
  if (!std::holds_alternative<std::nullptr_t>(result_ring.value)) {
    witness.result_edge = ResultEdgeRef{
        static_cast<std::size_t>(result_ring.integer()),
        static_cast<std::size_t>(required(object, "result_edge").integer())};
  }
  return witness;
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
      << indent(pretty, 1) << "\"version\"" << separator(pretty) << "2,"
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
  out << "]," << newline(pretty)
      << indent(pretty, 1) << "\"t_witnesses\"" << separator(pretty);
  writeWitnessesArray(out, result.t_witnesses, pretty, 1);
  out << "," << newline(pretty)
      << indent(pretty, 1) << "\"witnesses\"" << separator(pretty);
  writeWitnessesArray(out, result.t_witnesses, pretty, 1);
  out << newline(pretty) << "}";
  return out.str();
}

std::string witnessesToJson(const std::vector<TContactWitness>& witnesses,
                            bool pretty) {
  std::ostringstream out;
  writeWitnessesArray(out, witnesses, pretty, 0);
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

  for (const auto& receipt : required(object, "receipts").array()) {
    result.receipts.push_back(receipt.string());
  }

  const auto& statistics = required(object, "statistics").object();
  result.statistics.input_rings =
      static_cast<std::size_t>(required(statistics, "input_rings").integer());
  result.statistics.input_segments =
      static_cast<std::size_t>(required(statistics, "input_segments").integer());
  result.statistics.candidate_pairs =
      static_cast<std::size_t>(required(statistics, "candidate_pairs").integer());
  result.statistics.exact_intersections =
      static_cast<std::size_t>(required(statistics, "exact_intersections").integer());
  result.statistics.atomic_edges =
      static_cast<std::size_t>(required(statistics, "atomic_edges").integer());
  result.statistics.selected_edges =
      static_cast<std::size_t>(required(statistics, "selected_edges").integer());
  result.statistics.output_rings =
      static_cast<std::size_t>(required(statistics, "output_rings").integer());

  for (const auto& ring_value : required(object, "rings").array()) {
    const auto& ring_object = ring_value.object();
    OutputRing ring;
    ring.hole = jsonBool(required(ring_object, "hole"));
    const Json& parent = required(ring_object, "parent");
    if (!std::holds_alternative<std::nullptr_t>(parent.value)) {
      ring.parent = static_cast<std::size_t>(parent.integer());
    }
    ring.signed_double_area =
        parseRationalText(required(ring_object, "signed_double_area").string());
    for (const auto& point_value : required(ring_object, "points").array()) {
      const auto& exact = required(point_value.object(), "exact").array();
      ring.points.push_back(
          {parseRationalText(exact[0].string()),
           parseRationalText(exact[1].string())});
    }
    result.rings.push_back(std::move(ring));
  }

  for (const auto& contact_value : required(object, "contacts").array()) {
    const auto& contact_object = contact_value.object();
    Contact contact;
    contact.kind = parseContactKind(required(contact_object, "kind").string());
    contact.point = parseExactPoint(required(contact_object, "point"));
    const auto overlap = contact_object.find("overlap_end");
    if (overlap != contact_object.end()) {
      contact.overlap_end = parseExactPoint(overlap->second);
    }
    result.contacts.push_back(std::move(contact));
  }

  // Prefer the canonical key; accept the short alias written by older or
  // alternate producers.
  const auto witnesses_it = object.find("t_witnesses");
  const Json* witnesses_value = nullptr;
  if (witnesses_it != object.end()) {
    witnesses_value = &witnesses_it->second;
  } else {
    const auto alias_it = object.find("witnesses");
    if (alias_it != object.end()) witnesses_value = &alias_it->second;
  }
  if (witnesses_value != nullptr) {
    for (const auto& witness_value : witnesses_value->array()) {
      result.t_witnesses.push_back(parseWitness(witness_value));
    }
  }
  return result;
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

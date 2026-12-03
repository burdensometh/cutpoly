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

}  // namespace

Request parseRequestObject(const Json& parsed) {
  const auto& object = parsed.object();
  Request request;
  request.operation = parseOperation(required(object, "operation").string());
  request.subject = parseLayer(required(object, "subject"), "subject");
  request.clip = parseLayer(required(object, "clip"), "clip");
  return request;
}

Request requestFromJson(const std::string& text) {
  const Json parsed = Parser(text).parse();
  return parseRequestObject(parsed);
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

// ---------------------------------------------------------------------------
// Piece stitching protocol
// ---------------------------------------------------------------------------

Rational rationalFromExactString(const std::string& text) {
  const std::size_t slash = text.find('/');
  const std::string numerator_text =
      slash == std::string::npos ? text : text.substr(0, slash);
  const std::string denominator_text =
      slash == std::string::npos ? "1" : text.substr(slash + 1);
  BigInt numerator;
  BigInt denominator;
  std::istringstream numerator_stream(numerator_text);
  std::istringstream denominator_stream(denominator_text);
  numerator_stream >> numerator;
  denominator_stream >> denominator;
  return {numerator, denominator};
}

bool jsonBool(const Json& value) {
  if (!std::holds_alternative<bool>(value.value)) {
    throw std::invalid_argument("expected JSON boolean");
  }
  return std::get<bool>(value.value);
}

Result resultFromJsonValue(const Json& value) {
  const auto& object = value.object();
  Result result;
  result.operation = parseOperation(required(object, "operation").string());
  result.subject_fill =
      parseFillRule(required(object, "subject_fill").string());
  result.clip_fill = parseFillRule(required(object, "clip_fill").string());
  result.digest = required(object, "digest").string();
  for (const Json& ring_value : required(object, "rings").array()) {
    const auto& ring_object = ring_value.object();
    OutputRing ring;
    ring.hole = jsonBool(required(ring_object, "hole"));
    const Json& parent = required(ring_object, "parent");
    if (!std::holds_alternative<std::nullptr_t>(parent.value)) {
      ring.parent = static_cast<std::size_t>(parent.integer());
    }
    ring.signed_double_area =
        rationalFromExactString(required(ring_object, "signed_double_area").string());
    for (const Json& point_value : required(ring_object, "points").array()) {
      const auto& point_object = point_value.object();
      const auto& exact = required(point_object, "exact").array();
      if (exact.size() != 2) {
        throw std::invalid_argument("result point exact pair must have two "
                                    "components");
      }
      ring.points.push_back(
          {rationalFromExactString(exact[0].string()),
           rationalFromExactString(exact[1].string())});
    }
    result.rings.push_back(std::move(ring));
  }
  return result;
}

Result resultFromJson(const std::string& text) {
  return resultFromJsonValue(Parser(text).parse());
}

StitchJob stitchJobFromJson(const std::string& text) {
  const Json parsed = Parser(text).parse();
  const auto& object = parsed.object();
  StitchJob job;

  if (const auto options = object.find("options"); options != object.end()) {
    const auto& options_object = options->second.object();
    if (const auto found = options_object.find("validate_domain_bounds");
        found != options_object.end()) {
      job.options.validate_domain_bounds = jsonBool(found->second);
    }
    if (const auto found = options_object.find("verify_piece_digests");
        found != options_object.end()) {
      job.options.verify_piece_digests = jsonBool(found->second);
    }
  }

  if (const auto original = object.find("original_request");
      original != object.end() &&
      !std::holds_alternative<std::nullptr_t>(original->second.value)) {
    job.original_request = parseRequestObject(original->second);
  }

  for (const Json& piece_value : required(object, "pieces").array()) {
    const auto& piece_object = piece_value.object();
    PieceSpec piece;
    piece.id = required(piece_object, "id").string();
    const auto& domain = required(piece_object, "domain").object();
    const auto& minimum = required(domain, "min").array();
    const auto& maximum = required(domain, "max").array();
    if (minimum.size() != 2 || maximum.size() != 2) {
      throw std::invalid_argument("piece domain must contain min and max "
                                  "points with x and y");
    }
    piece.domain.min = {minimum[0].integer(), minimum[1].integer()};
    piece.domain.max = {maximum[0].integer(), maximum[1].integer()};
    piece.request = parseRequestObject(required(piece_object, "request"));
    if (const auto result = piece_object.find("result");
        result != piece_object.end() &&
        !std::holds_alternative<std::nullptr_t>(result->second.value)) {
      piece.result = resultFromJsonValue(result->second);
    }
    job.pieces.push_back(std::move(piece));
  }

  for (const Json& seam_value : required(object, "seams").array()) {
    const auto& seam_object = seam_value.object();
    SeamSpec seam;
    seam.id = required(seam_object, "id").string();
    const auto& pieces = required(seam_object, "pieces").array();
    if (pieces.size() != 2) {
      throw std::invalid_argument("seam '" + seam.id +
                                  "' must reference exactly two pieces");
    }
    seam.piece_a = pieces[0].string();
    seam.piece_b = pieces[1].string();
    const auto& a = required(seam_object, "a").array();
    const auto& b = required(seam_object, "b").array();
    if (a.size() != 2 || b.size() != 2) {
      throw std::invalid_argument("seam '" + seam.id + "' endpoints must be "
                                                      "[x,y] pairs");
    }
    seam.a = {a[0].integer(), a[1].integer()};
    seam.b = {b[0].integer(), b[1].integer()};
    job.seams.push_back(std::move(seam));
  }

  return job;
}

std::string intPointJson(const IntPoint& point) {
  return "[" + std::to_string(point.x) + "," + std::to_string(point.y) + "]";
}

std::string rationalExactJson(const Rational& value) {
  std::ostringstream out;
  out << "\"" << value.numerator() << "\"";
  if (!value.isInteger()) out << ",\"" << value.denominator() << "\"";
  else out << ",\"1\"";
  return "[" + out.str() + "]";
}

const char* seamActionName(SeamIntervalAction action) {
  switch (action) {
    case SeamIntervalAction::Canceled:
      return "canceled";
    case SeamIntervalAction::KeepA:
      return "keep_a";
    case SeamIntervalAction::KeepB:
      return "keep_b";
    case SeamIntervalAction::Absent:
      return "absent";
  }
  return "absent";
}

std::string stitchJobToJson(const StitchJob& job, bool pretty) {
  std::ostringstream out;
  out << "{" << newline(pretty)
      << indent(pretty, 1) << "\"version\"" << separator(pretty) << "3,"
      << newline(pretty)
      << indent(pretty, 1) << "\"options\"" << separator(pretty) << "{"
      << "\"validate_domain_bounds\":"
      << (job.options.validate_domain_bounds ? "true" : "false") << ","
      << "\"verify_piece_digests\":"
      << (job.options.verify_piece_digests ? "true" : "false") << "},"
      << newline(pretty)
      << indent(pretty, 1) << "\"original_request\"" << separator(pretty);
  if (job.original_request.has_value()) {
    out << requestToJson(*job.original_request, false);
  } else {
    out << "null";
  }
  out << "," << newline(pretty) << indent(pretty, 1) << "\"pieces\""
      << separator(pretty) << "[";
  for (std::size_t i = 0; i < job.pieces.size(); ++i) {
    const PieceSpec& piece = job.pieces[i];
    out << (i == 0 ? newline(pretty) : "," + newline(pretty))
        << indent(pretty, 2) << "{" << newline(pretty)
        << indent(pretty, 3) << "\"id\"" << separator(pretty) << "\""
        << escape(piece.id) << "\"," << newline(pretty)
        << indent(pretty, 3) << "\"domain\"" << separator(pretty) << "{"
        << "\"min\":" << intPointJson(piece.domain.min)
        << ",\"max\":" << intPointJson(piece.domain.max) << "},"
        << newline(pretty)
        << indent(pretty, 3) << "\"request\"" << separator(pretty)
        << requestToJson(piece.request, false) << "," << newline(pretty)
        << indent(pretty, 3) << "\"result\"" << separator(pretty);
    if (piece.result.has_value()) {
      out << resultToJson(*piece.result, false);
    } else {
      out << "null";
    }
    out << newline(pretty) << indent(pretty, 2) << "}";
  }
  out << newline(pretty) << indent(pretty, 1) << "]," << newline(pretty)
      << indent(pretty, 1) << "\"seams\"" << separator(pretty) << "[";
  for (std::size_t i = 0; i < job.seams.size(); ++i) {
    const SeamSpec& seam = job.seams[i];
    out << (i == 0 ? newline(pretty) : "," + newline(pretty))
        << indent(pretty, 2) << "{" << newline(pretty)
        << indent(pretty, 3) << "\"id\"" << separator(pretty) << "\""
        << escape(seam.id) << "\"," << newline(pretty)
        << indent(pretty, 3) << "\"pieces\"" << separator(pretty)
        << "[\"" << escape(seam.piece_a) << "\",\"" << escape(seam.piece_b)
        << "\"]," << newline(pretty)
        << indent(pretty, 3) << "\"a\"" << separator(pretty)
        << intPointJson(seam.a) << "," << newline(pretty)
        << indent(pretty, 3) << "\"b\"" << separator(pretty)
        << intPointJson(seam.b) << newline(pretty)
        << indent(pretty, 2) << "}";
  }
  out << newline(pretty) << indent(pretty, 1) << "]" << newline(pretty)
      << "}";
  return out.str();
}

std::string stitchReportToJson(const StitchReport& report, bool pretty) {
  std::ostringstream out;
  out << "{" << newline(pretty)
      << indent(pretty, 1) << "\"version\"" << separator(pretty) << "3,"
      << newline(pretty)
      << indent(pretty, 1) << "\"ok\"" << separator(pretty) << "true,"
      << newline(pretty)
      << indent(pretty, 1) << "\"piece_count\"" << separator(pretty)
      << report.piece_count << "," << newline(pretty)
      << indent(pretty, 1) << "\"seam_count\"" << separator(pretty)
      << report.seam_count << "," << newline(pretty)
      << indent(pretty, 1) << "\"warnings\"" << separator(pretty) << "[";
  for (std::size_t i = 0; i < report.warnings.size(); ++i) {
    if (i != 0) out << ",";
    out << "\"" << escape(report.warnings[i]) << "\"";
  }
  out << "]," << newline(pretty)
      << indent(pretty, 1) << "\"equivalence\"" << separator(pretty) << "{"
      << "\"checked\":" << (report.equivalence.checked ? "true" : "false")
      << ",\"area_match\":"
      << (report.equivalence.area_match ? "true" : "false")
      << ",\"digest_match\":"
      << (report.equivalence.digest_match ? "true" : "false")
      << ",\"rings_match\":"
      << (report.equivalence.rings_match ? "true" : "false")
      << ",\"stitched_double_area\":"
      << "\"" << report.equivalence.stitched_double_area.str() << "\","
      << "\"one_shot_double_area\":"
      << "\"" << report.equivalence.one_shot_double_area.str() << "\"}"
      << "," << newline(pretty)
      << indent(pretty, 1) << "\"verification\"" << separator(pretty);
  if (report.verification.has_value()) {
    out << verificationToJson(*report.verification, false);
  } else {
    out << "null";
  }
  out << "," << newline(pretty)
      << indent(pretty, 1) << "\"seams\"" << separator(pretty) << "[";
  for (std::size_t si = 0; si < report.seams.size(); ++si) {
    const SeamReport& seam = report.seams[si];
    out << (si == 0 ? newline(pretty) : "," + newline(pretty))
        << indent(pretty, 2) << "{" << newline(pretty)
        << indent(pretty, 3) << "\"id\"" << separator(pretty) << "\""
        << escape(seam.id) << "\"," << newline(pretty)
        << indent(pretty, 3) << "\"piece_a\"" << separator(pretty) << "\""
        << escape(seam.piece_a) << "\"," << newline(pretty)
        << indent(pretty, 3) << "\"piece_b\"" << separator(pretty) << "\""
        << escape(seam.piece_b) << "\"," << newline(pretty)
        << indent(pretty, 3) << "\"canceled_intervals\"" << separator(pretty)
        << seam.canceled_intervals << "," << newline(pretty)
        << indent(pretty, 3) << "\"retained_intervals\"" << separator(pretty)
        << seam.retained_intervals << "," << newline(pretty)
        << indent(pretty, 3) << "\"intervals\"" << separator(pretty) << "[";
    for (std::size_t ii = 0; ii < seam.intervals.size(); ++ii) {
      const SeamIntervalReport& interval = seam.intervals[ii];
      if (ii != 0) out << ",";
      out << newline(pretty) << indent(pretty, 4) << "{"
          << "\"lo\":[" << rationalExactJson(interval.lo.x) << ","
          << rationalExactJson(interval.lo.y) << "],"
          << "\"hi\":[" << rationalExactJson(interval.hi.x) << ","
          << rationalExactJson(interval.hi.y) << "]"
          << ",\"action\":\"" << seamActionName(interval.action) << "\""
          << ",\"coverage_a\":" << (interval.coverage_a ? "true" : "false")
          << ",\"coverage_b\":" << (interval.coverage_b ? "true" : "false")
          << "}";
    }
    if (!seam.intervals.empty()) out << newline(pretty)
                                     << indent(pretty, 3);
    out << "]" << newline(pretty) << indent(pretty, 2) << "}";
  }
  out << newline(pretty) << indent(pretty, 1) << "]," << newline(pretty)
      << indent(pretty, 1) << "\"result\"" << separator(pretty)
      << resultToJson(report.result, false) << newline(pretty) << "}";
  return out.str();
}

}  // namespace cutpoly

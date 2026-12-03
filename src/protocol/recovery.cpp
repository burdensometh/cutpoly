#include "cutpoly/engine.hpp"

#include "protocol/json_internal.hpp"

#include <cctype>
#include <set>
#include <stdexcept>
#include <string>

namespace cutpoly {
namespace {

using jsonio::Json;
using jsonio::JsonObject;
using jsonio::Parser;

const Json& field(const JsonObject& object, const std::string& key) {
  const auto found = object.find(key);
  if (found == object.end()) {
    throw std::invalid_argument("missing result field: " + key);
  }
  return found->second;
}

bool allDigits(const std::string& text) {
  if (text.empty()) return false;
  for (const char character : text) {
    if (!std::isdigit(static_cast<unsigned char>(character))) return false;
  }
  return true;
}

BigInt parseBigUnsigned(const std::string& text, const std::string& label) {
  if (!allDigits(text)) {
    throw std::invalid_argument(label + " is not an exact integer: " + text);
  }
  try {
    return BigInt(text);
  } catch (const std::exception&) {
    throw std::invalid_argument(label + " integer is not representable: " + text);
  }
}

// Exact fractions are the sole source of truth for recovery. They must be
// canonical: optional '-' sign, no leading zeroes, positive denominator, and
// fully reduced. Anything else (truncation, decimals, '1e3', '+1', '2/4')
// is rejected rather than silently reinterpreted.
Rational parseCanonicalRational(const std::string& text, const std::string& label) {
  if (text.empty()) {
    throw std::invalid_argument(label + " fraction is empty");
  }
  std::size_t cursor = 0;
  bool negative = false;
  if (text[cursor] == '-') {
    negative = true;
    ++cursor;
  }
  const std::size_t slash = text.find('/', cursor);
  const std::string numerator_text =
      text.substr(cursor, slash == std::string::npos ? std::string::npos
                                                     : slash - cursor);
  if (numerator_text.empty() || !allDigits(numerator_text)) {
    throw std::invalid_argument(label + " has a malformed numerator: " + text);
  }
  if (numerator_text.size() > 1 && numerator_text.front() == '0') {
    throw std::invalid_argument(label + " numerator is not canonical: " + text);
  }
  BigInt numerator = parseBigUnsigned(numerator_text, label);

  BigInt denominator = 1;
  if (slash != std::string::npos) {
    const std::string denominator_text = text.substr(slash + 1);
    if (denominator_text.empty() || !allDigits(denominator_text)) {
      throw std::invalid_argument(label + " has a malformed denominator: " + text);
    }
    if (denominator_text.front() == '0') {
      throw std::invalid_argument(label + " denominator must be positive: " + text);
    }
    if (denominator_text.size() > 1 && denominator_text.front() == '0') {
      throw std::invalid_argument(label + " denominator is not canonical: " + text);
    }
    denominator = parseBigUnsigned(denominator_text, label);
  }
  if (negative) numerator = -numerator;

  Rational value(numerator, denominator);
  // The Rational constructor normalizes sign and reduction; re-encoding must
  // reproduce the stored bytes byte-for-byte, otherwise it was not canonical.
  if (value.str() != text) {
    throw std::invalid_argument(label + " fraction is not in canonical form: " + text);
  }
  return value;
}

RationalPoint parseExactPoint(const Json& value, const std::string& label) {
  const auto& pair = value.array();
  if (pair.size() != 2) {
    throw std::invalid_argument(label + " exact point must hold x and y");
  }
  return {parseCanonicalRational(pair[0].string(), label + " x"),
          parseCanonicalRational(pair[1].string(), label + " y")};
}

// Decimals exist for ordinary consumers only; confirm they are structurally
// present but never read their values while rebuilding the result.
void requireDecimalPair(const Json& value, const std::string& label) {
  const auto& pair = value.array();
  if (pair.size() != 2) {
    throw std::invalid_argument(label + " decimal pair must hold x and y");
  }
  for (const Json& coordinate : pair) {
    if (!std::holds_alternative<double>(coordinate.value) &&
        !std::holds_alternative<std::int64_t>(coordinate.value)) {
      throw std::invalid_argument(label + " decimal pair must be numeric");
    }
  }
}

bool exactPointInRing(const RationalPoint& point,
                      const std::vector<RationalPoint>& ring) {
  bool inside = false;
  for (std::size_t i = 0; i < ring.size(); ++i) {
    const RationalPoint& a = ring[i];
    const RationalPoint& b = ring[(i + 1) % ring.size()];
    if (cross(a, b, point).isZero()) {
      const Rational min_x = a.x < b.x ? a.x : b.x;
      const Rational max_x = a.x < b.x ? b.x : a.x;
      const Rational min_y = a.y < b.y ? a.y : b.y;
      const Rational max_y = a.y < b.y ? b.y : a.y;
      if (point.x >= min_x && point.x <= max_x && point.y >= min_y &&
          point.y <= max_y) {
        return true;
      }
    }
    const bool crosses = (a.y > point.y) != (b.y > point.y);
    if (crosses) {
      const Rational at_x =
          a.x + (point.y - a.y) * (b.x - a.x) / (b.y - a.y);
      if (at_x > point.x) inside = !inside;
    }
  }
  return inside;
}

Rational ringAbsArea(const OutputRing& ring) {
  Rational area = ring.signed_double_area;
  if (area.sign() < 0) area = -area;
  return area;
}

bool pointLess(const RationalPoint& lhs, const RationalPoint& rhs) {
  if (lhs.x != rhs.x) return lhs.x < rhs.x;
  return lhs.y < rhs.y;
}

ContactKind parseContactKind(const std::string& text) {
  if (text == "proper_crossing") return ContactKind::ProperCrossing;
  if (text == "endpoint_touch") return ContactKind::EndpointTouch;
  if (text == "t_junction") return ContactKind::TJunction;
  if (text == "collinear_overlap") return ContactKind::CollinearOverlap;
  throw std::invalid_argument("unknown contact kind: " + text);
}

}  // namespace

Result resultFromJson(const std::string& text) {
  const Json parsed = Parser(text).parse();
  const auto& root = parsed.object();

  if (field(root, "version").integer() != 2) {
    throw std::invalid_argument("result snapshot must declare version 2");
  }
  Result result;
  result.operation = parseOperation(field(root, "operation").string());
  result.subject_fill = parseFillRule(field(root, "subject_fill").string());
  result.clip_fill = parseFillRule(field(root, "clip_fill").string());
  const std::string stored_digest = field(root, "digest").string();

  const auto& receipts = field(root, "receipts").array();
  static const std::string expected_receipts[] = {"parsed", "noded", "selected",
                                                  "normalized"};
  if (receipts.size() != std::size(expected_receipts)) {
    throw std::invalid_argument("result receipt chain must contain all four phases");
  }
  for (std::size_t i = 0; i < receipts.size(); ++i) {
    const std::string receipt = receipts[i].string();
    if (receipt != expected_receipts[i]) {
      throw std::invalid_argument("result receipt chain is out of order: " + receipt);
    }
    result.receipts.push_back(receipt);
  }

  const auto& statistics = field(root, "statistics").object();
  result.statistics.input_rings =
      static_cast<std::size_t>(field(statistics, "input_rings").integer());
  result.statistics.input_segments =
      static_cast<std::size_t>(field(statistics, "input_segments").integer());
  result.statistics.candidate_pairs =
      static_cast<std::size_t>(field(statistics, "candidate_pairs").integer());
  result.statistics.exact_intersections =
      static_cast<std::size_t>(field(statistics, "exact_intersections").integer());
  result.statistics.atomic_edges =
      static_cast<std::size_t>(field(statistics, "atomic_edges").integer());
  result.statistics.selected_edges =
      static_cast<std::size_t>(field(statistics, "selected_edges").integer());
  result.statistics.output_rings =
      static_cast<std::size_t>(field(statistics, "output_rings").integer());

  const auto& rings = field(root, "rings").array();
  if (result.statistics.output_rings != rings.size()) {
    throw std::invalid_argument(
        "statistics.output_rings does not match the number of rings");
  }

  std::set<std::string> directed_edges;
  for (std::size_t ring_index = 0; ring_index < rings.size(); ++ring_index) {
    const std::string label = "ring[" + std::to_string(ring_index) + "]";
    const auto& object = rings[ring_index].object();
    OutputRing ring;
    ring.hole = field(object, "hole").boolean();
    const Json& parent_value = field(object, "parent");
    if (parent_value.isNull()) {
      ring.parent = std::nullopt;
    } else if (std::holds_alternative<std::int64_t>(parent_value.value)) {
      const std::int64_t parent = parent_value.integer();
      if (parent < 0) {
        throw std::invalid_argument(label + " parent index is negative");
      }
      ring.parent = static_cast<std::size_t>(parent);
    } else {
      throw std::invalid_argument(label + " parent must be an integer or null");
    }
    ring.signed_double_area = parseCanonicalRational(
        field(object, "signed_double_area").string(),
        label + " signed_double_area");

    const auto& points = field(object, "points").array();
    if (points.size() < 3) {
      throw std::invalid_argument(label + " has fewer than three vertices");
    }
    for (std::size_t point_index = 0; point_index < points.size(); ++point_index) {
      const std::string point_label =
          label + " point[" + std::to_string(point_index) + "]";
      const auto& point_object = points[point_index].object();
      requireDecimalPair(field(point_object, "decimal"), point_label);
      ring.points.push_back(parseExactPoint(field(point_object, "exact"),
                                            point_label));
    }

    const Rational recomputed_area = signedDoubleArea(ring.points);
    if (recomputed_area.isZero()) {
      throw std::invalid_argument(label + " encloses no area");
    }
    if (recomputed_area != ring.signed_double_area) {
      throw std::invalid_argument(
          label + " stored signed_double_area disagrees with its exact points");
    }
    if (ring.hole != (recomputed_area.sign() < 0)) {
      throw std::invalid_argument(
          label + " orientation does not match its hole flag");
    }
    if (!ring.hole && ring.parent.has_value()) {
      throw std::invalid_argument(label + " is a shell but carries a parent");
    }
    if (ring.hole && !ring.parent.has_value()) {
      throw std::invalid_argument(label + " is a hole without a parent shell");
    }

    // Canonical output starts at the lexicographically smallest vertex and
    // contains no collinear or repeated vertices, so refuse truncated rings.
    for (std::size_t i = 1; i < ring.points.size(); ++i) {
      if (pointLess(ring.points[i], ring.points.front())) {
        throw std::invalid_argument(label + " is not rotated to its first vertex");
      }
    }
    for (std::size_t i = 0; i < ring.points.size(); ++i) {
      const RationalPoint& a = ring.points[i];
      const RationalPoint& b = ring.points[(i + 1) % ring.points.size()];
      if (a == b) {
        throw std::invalid_argument(label + " contains a zero-length edge");
      }
      const RationalPoint& previous =
          ring.points[(i + ring.points.size() - 1) % ring.points.size()];
      if (cross(previous, a, b).isZero()) {
        throw std::invalid_argument(label + " contains a collinear vertex");
      }
      const std::string forward = pointKey(a) + ">" + pointKey(b);
      const std::string reverse = pointKey(b) + ">" + pointKey(a);
      if (directed_edges.contains(forward) || directed_edges.contains(reverse)) {
        throw std::invalid_argument(
            label + " repeats a boundary edge already used by another ring");
      }
      directed_edges.insert(forward);
    }
    result.rings.push_back(std::move(ring));
  }

  // Parent indices must resolve to a shell that geometrically contains the
  // hole, and that shell must be the smallest containing shell, exactly as
  // normalization would assign. No half-built parent table is kept on failure.
  for (std::size_t i = 0; i < result.rings.size(); ++i) {
    const OutputRing& hole = result.rings[i];
    if (!hole.hole) continue;
    const std::size_t parent = *hole.parent;
    if (parent >= result.rings.size() || result.rings[parent].hole) {
      throw std::invalid_argument(
          "ring[" + std::to_string(i) + "] parent is not a shell in this snapshot");
    }
    const RationalPoint anchor = hole.points.front();
    if (!exactPointInRing(anchor, result.rings[parent].points)) {
      throw std::invalid_argument(
          "ring[" + std::to_string(i) + "] is not contained by its parent shell");
    }
    const Rational parent_area = ringAbsArea(result.rings[parent]);
    for (std::size_t j = 0; j < result.rings.size(); ++j) {
      const OutputRing& candidate = result.rings[j];
      if (candidate.hole || !exactPointInRing(anchor, candidate.points)) continue;
      const Rational candidate_area = ringAbsArea(candidate);
      if (candidate_area < parent_area) {
        throw std::invalid_argument(
            "ring[" + std::to_string(i) +
            "] parent is not the smallest containing shell");
      }
    }
  }

  const auto& contacts = field(root, "contacts").array();
  for (std::size_t i = 0; i < contacts.size(); ++i) {
    const std::string label = "contact[" + std::to_string(i) + "]";
    const auto& object = contacts[i].object();
    Contact contact;
    contact.kind = parseContactKind(field(object, "kind").string());
    contact.point = parseExactPoint(field(object, "point"), label + " point");
    const auto overlap = object.find("overlap_end");
    if (overlap != object.end()) {
      contact.overlap_end =
          parseExactPoint(overlap->second, label + " overlap_end");
    }
    result.contacts.push_back(std::move(contact));
  }

  // Recompute the deterministic digest from the recovered geometry. A changed
  // byte anywhere in the canonical payload means the snapshot is not the one
  // originally materialized, so reopening must fail rather than proceed.
  result.digest = canonicalResultDigest(result);
  if (result.digest != stored_digest) {
    throw std::invalid_argument(
        "snapshot digest " + stored_digest + " does not match recomputed digest " +
        result.digest);
  }
  return result;
}

}  // namespace cutpoly

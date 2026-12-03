#include "internal.hpp"

#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <vector>

namespace cutpoly {
namespace {

void maybeInterrupt(const char* phase) {
  const char* requested = std::getenv("CUTPOLY_FAIL_AFTER");
  if (requested != nullptr && std::string(requested) == phase) {
    throw std::runtime_error(std::string("controlled interruption after ") + phase);
  }
}

// Fill rule of every block; an empty layer behaves as one empty even-odd
// block so equivalent requests share metadata and digests.
std::vector<FillRule> blockFills(const Layer& layer) {
  std::vector<FillRule> fills;
  fills.reserve(layer.blocks.size());
  for (const auto& block : layer.blocks) fills.push_back(block.fill_rule);
  if (fills.empty()) fills.push_back(FillRule::EvenOdd);
  return fills;
}

std::size_t ringCount(const Layer& layer) {
  std::size_t total = 0;
  for (const auto& block : layer.blocks) total += block.rings.size();
  return total;
}

// Exact binary expansion of a finite long double: value = significand * 2^shift.
Rational rationalFromLongDouble(long double value) {
  if (!std::isfinite(value)) {
    throw std::invalid_argument("inspect coordinates must be finite");
  }
  if (value == 0.0L) return Rational(0);
  int exponent = 0;
  const long double mantissa = std::frexp(value, &exponent);
  constexpr int kDigits = std::numeric_limits<long double>::digits;
  const BigInt significand(std::ldexp(mantissa, kDigits));
  const int shift = exponent - kDigits;
  BigInt numerator = significand;
  BigInt denominator = 1;
  if (shift >= 0) {
    numerator <<= shift;
  } else {
    denominator <<= -shift;
  }
  return Rational(numerator, denominator);
}

std::string canonicalPayload(const Result& result) {
  std::string payload = toString(result.operation) + "|" +
                        internal::fillSummary(result.subject_block_fills) + "|" +
                        internal::fillSummary(result.clip_block_fills);
  for (const auto& ring : result.rings) {
    payload += ring.hole ? "|H:" : "|S:";
    payload += ring.parent.has_value() ? std::to_string(*ring.parent) : "-";
    for (const auto& point : ring.points) payload += ";" + pointKey(point);
  }
  return payload;
}

}  // namespace

Result Engine::overlay(const Request& request) const {
  Result result;
  result.operation = request.operation;
  result.subject_block_fills = blockFills(request.subject);
  result.clip_block_fills = blockFills(request.clip);
  result.subject_fill = result.subject_block_fills.front();
  result.clip_fill = result.clip_block_fills.front();
  result.statistics.input_rings =
      ringCount(request.subject) + ringCount(request.clip);
  result.receipts.push_back("parsed");
  maybeInterrupt("parsed");

  internal::NodingResult noding = internal::node(request);
  result.statistics.input_segments = noding.sources.size();
  result.statistics.candidate_pairs = noding.candidate_pairs;
  result.statistics.exact_intersections = noding.exact_intersections;
  result.statistics.atomic_edges = noding.edges.size();
  result.contacts = noding.contacts;
  result.receipts.push_back("noded");
  maybeInterrupt("noded");

  internal::SelectionResult selection = internal::selectBoundary(request, noding);
  result.statistics.selected_edges = selection.edges.size();
  result.receipts.push_back("selected");
  maybeInterrupt("selected");

  auto raw_rings = internal::stitch(selection);
  result.rings = internal::normalize(std::move(raw_rings));
  result.statistics.output_rings = result.rings.size();
  result.receipts.push_back("normalized");
  result.digest = stableDigest(canonicalPayload(result));
  maybeInterrupt("normalized");
  return result;
}

PointLocation Engine::inspect(const Request& request, long double x,
                              long double y) const {
  const RationalPoint point{rationalFromLongDouble(x),
                            rationalFromLongDouble(y)};
  PointLocation location;
  location.subject_inside = internal::pointInLayerExact(request.subject, point);
  location.clip_inside = internal::pointInLayerExact(request.clip, point);
  location.result_inside = internal::booleanValue(
      request.operation, location.subject_inside, location.clip_inside);
  const auto subject_edges =
      internal::classifyLayerEdgePoint(request.subject, point);
  location.on_subject_boundary = subject_edges.true_boundary;
  location.on_subject_internal_edge = subject_edges.internal_edge;
  const auto clip_edges = internal::classifyLayerEdgePoint(request.clip, point);
  location.on_clip_boundary = clip_edges.true_boundary;
  location.on_clip_internal_edge = clip_edges.internal_edge;
  return location;
}

VerificationReport Engine::verify(const Request& request, const Result& result,
                                  std::size_t grid_resolution) const {
  return internal::verifyResult(request, result, grid_resolution);
}

std::string toString(FillRule rule) {
  switch (rule) {
    case FillRule::EvenOdd:
      return "even_odd";
    case FillRule::NonZero:
      return "non_zero";
    case FillRule::Positive:
      return "positive";
    case FillRule::Negative:
      return "negative";
  }
  return "unknown";
}

std::string toString(Operation operation) {
  switch (operation) {
    case Operation::Union:
      return "union";
    case Operation::Intersection:
      return "intersection";
    case Operation::Difference:
      return "difference";
    case Operation::Xor:
      return "xor";
  }
  return "unknown";
}

std::string toString(ContactKind kind) {
  switch (kind) {
    case ContactKind::ProperCrossing:
      return "proper_crossing";
    case ContactKind::EndpointTouch:
      return "endpoint_touch";
    case ContactKind::TJunction:
      return "t_junction";
    case ContactKind::CollinearOverlap:
      return "collinear_overlap";
  }
  return "unknown";
}

FillRule parseFillRule(const std::string& text) {
  if (text == "even_odd") return FillRule::EvenOdd;
  if (text == "non_zero") return FillRule::NonZero;
  if (text == "positive") return FillRule::Positive;
  if (text == "negative") return FillRule::Negative;
  throw std::invalid_argument("unsupported fill rule: " + text);
}

Operation parseOperation(const std::string& text) {
  if (text == "union") return Operation::Union;
  if (text == "intersection") return Operation::Intersection;
  if (text == "difference") return Operation::Difference;
  if (text == "xor") return Operation::Xor;
  throw std::invalid_argument("unsupported operation: " + text);
}

}  // namespace cutpoly

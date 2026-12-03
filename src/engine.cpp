#include "internal.hpp"

#include <cstdlib>
#include <stdexcept>

namespace cutpoly {
namespace {

void maybeInterrupt(const char* phase) {
  const char* requested = std::getenv("CUTPOLY_FAIL_AFTER");
  if (requested != nullptr && std::string(requested) == phase) {
    throw std::runtime_error(std::string("controlled interruption after ") + phase);
  }
}

// Digest payload keyed by content-derived ring ids and *parent ids*, never by
// positional indices, so the digest is invariant to component ordering and
// reordering must not perturb values the identity scheme guarantees.
std::string canonicalPayload(const Result& result) {
  std::string payload = toString(result.operation) + "|" +
                        toString(result.subject_fill) + "|" +
                        toString(result.clip_fill);
  for (const auto& ring : result.rings) {
    payload += ring.hole ? "|H:" : "|S:";
    payload += ring.id;
    if (ring.hole && ring.parent.has_value()) {
      payload += "|p:";
      payload += result.rings[*ring.parent].id;
    } else {
      payload += "|p:-";
    }
    for (const auto& point : ring.points) payload += ";" + pointKey(point);
  }
  return payload;
}

}  // namespace

Result Engine::overlay(const Request& request) const {
  Result result;
  result.operation = request.operation;
  result.subject_fill = request.subject.fill_rule;
  result.clip_fill = request.clip.fill_rule;
  result.statistics.input_rings = request.subject.rings.size() + request.clip.rings.size();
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
  PointLocation location;
  location.subject_inside =
      internal::pointInLayer(request.subject, x, y, &location.on_subject_boundary);
  location.clip_inside =
      internal::pointInLayer(request.clip, x, y, &location.on_clip_boundary);
  location.result_inside = internal::booleanValue(
      request.operation, location.subject_inside, location.clip_inside);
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

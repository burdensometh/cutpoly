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

std::string canonicalPayload(const Result& result) {
  std::string payload = toString(result.operation) + "|" +
                        toString(result.subject_fill) + "|" +
                        toString(result.clip_fill);
  if (result.projection.has_value()) {
    const Projection& projection = *result.projection;
    payload += "|PROJ:" + toString(projection.source) + ">" +
               toString(projection.source == ProjectionLayer::Subject
                            ? ProjectionLayer::Clip
                            : ProjectionLayer::Subject) +
               "|s=" + projection.scale.str() +
               "|tx=" + projection.translate_x.str() +
               "|ty=" + projection.translate_y.str();
  }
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
  result.subject_fill = request.subject.fill_rule;
  result.clip_fill = request.clip.fill_rule;
  result.statistics.input_rings = request.subject.rings.size() + request.clip.rings.size();
  result.receipts.push_back("parsed");
  maybeInterrupt("parsed");

  // Everything downstream runs in the single exact target coordinate frame:
  // the unprojected layer's native coordinates, with the source layer mapped
  // by its rational affine projection.
  internal::WorkingRequest working = internal::buildWorkingRequest(request);
  result.projection = working.projection;

  internal::NodingResult noding = internal::node(working);
  result.statistics.input_segments = noding.sources.size();
  result.statistics.candidate_pairs = noding.candidate_pairs;
  result.statistics.exact_intersections = noding.exact_intersections;
  result.statistics.atomic_edges = noding.edges.size();
  result.contacts = noding.contacts;
  result.receipts.push_back("noded");
  maybeInterrupt("noded");

  internal::SelectionResult selection = internal::selectBoundary(working, noding);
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
  const internal::WorkingRequest working = internal::buildWorkingRequest(request);
  PointLocation location;
  bool subject_boundary = false;
  bool clip_boundary = false;
  location.subject_inside = internal::pointInRationalLayerFloating(
      working.subject, x, y, &subject_boundary);
  location.clip_inside = internal::pointInRationalLayerFloating(
      working.clip, x, y, &clip_boundary);
  location.on_subject_boundary = subject_boundary;
  location.on_clip_boundary = clip_boundary;
  location.result_inside = internal::booleanValue(
      request.operation, location.subject_inside, location.clip_inside);
  return location;
}

PointLocation Engine::inspect(const Request& request,
                              const RationalPoint& point) const {
  const internal::WorkingRequest working = internal::buildWorkingRequest(request);
  PointLocation location;
  bool subject_boundary = false;
  bool clip_boundary = false;
  location.subject_inside = internal::pointInRationalLayerExact(
      working.subject, point, &subject_boundary);
  location.clip_inside = internal::pointInRationalLayerExact(
      working.clip, point, &clip_boundary);
  location.on_subject_boundary = subject_boundary;
  location.on_clip_boundary = clip_boundary;
  location.result_inside = internal::booleanValue(
      request.operation, location.subject_inside, location.clip_inside);
  return location;
}

VerificationReport Engine::verify(const Request& request, const Result& result,
                                  std::size_t grid_resolution) const {
  const internal::WorkingRequest working = internal::buildWorkingRequest(request);
  return internal::verifyResult(working, result, grid_resolution);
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

std::string toString(ProjectionLayer layer) {
  switch (layer) {
    case ProjectionLayer::Subject:
      return "subject";
    case ProjectionLayer::Clip:
      return "clip";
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

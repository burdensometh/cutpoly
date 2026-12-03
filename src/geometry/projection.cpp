#include "internal.hpp"

#include <stdexcept>

namespace cutpoly::internal {
namespace {

void validateRing(const IntRing& ring, const char* layer_name,
                  std::size_t ring_index) {
  if (ring.size() < 3) {
    throw std::invalid_argument(std::string(layer_name) + " ring " +
                                std::to_string(ring_index) +
                                " has fewer than three vertices");
  }
  std::size_t distinct = 0;
  for (std::size_t i = 0; i < ring.size(); ++i) {
    bool first = true;
    for (std::size_t j = 0; j < i; ++j) {
      if (ring[j] == ring[i]) {
        first = false;
        break;
      }
    }
    if (first) ++distinct;
  }
  if (distinct < 3) {
    throw std::invalid_argument(std::string(layer_name) + " ring " +
                                std::to_string(ring_index) +
                                " has fewer than three distinct vertices");
  }
}

void validateLayer(const Layer& layer, const char* layer_name) {
  for (std::size_t ring_index = 0; ring_index < layer.rings.size(); ++ring_index) {
    validateRing(layer.rings[ring_index], layer_name, ring_index);
  }
}

std::vector<RationalPoint> liftRing(const IntRing& ring,
                                    const Projection* projection) {
  std::vector<RationalPoint> lifted;
  lifted.reserve(ring.size());
  for (const IntPoint& point : ring) {
    RationalPoint target{Rational(point.x), Rational(point.y)};
    if (projection != nullptr) target = projection->mapPoint(target);
    lifted.push_back(target);
  }
  return lifted;
}

}  // namespace

WorkingRequest buildWorkingRequest(const Request& request) {
  // Validate the raw signed-64-bit input exactly as the baseline noder did,
  // before any coordinate transform can obscure a malformed ring.
  validateLayer(request.subject, "subject");
  validateLayer(request.clip, "clip");

  if (request.projection.has_value() && request.projection->scale.isZero()) {
    // A zero ratio collapses the projected layer to a single point and would
    // make every overlay result meaningless; reject the whole request instead
    // of producing a degenerate geometry.
    throw std::invalid_argument(
        "projection scale must be a non-zero rational ratio");
  }

  WorkingRequest working;
  working.operation = request.operation;
  working.subject.fill_rule = request.subject.fill_rule;
  working.clip.fill_rule = request.clip.fill_rule;
  working.projection = request.projection;

  const Projection* projection =
      request.projection.has_value() ? &*request.projection : nullptr;
  const bool project_subject =
      projection != nullptr && projection->source == ProjectionLayer::Subject;
  const bool project_clip =
      projection != nullptr && projection->source == ProjectionLayer::Clip;

  working.subject.rings.reserve(request.subject.rings.size());
  for (const IntRing& ring : request.subject.rings) {
    working.subject.rings.push_back(
        liftRing(ring, project_subject ? projection : nullptr));
  }
  working.clip.rings.reserve(request.clip.rings.size());
  for (const IntRing& ring : request.clip.rings) {
    working.clip.rings.push_back(
        liftRing(ring, project_clip ? projection : nullptr));
  }
  return working;
}

}  // namespace cutpoly::internal

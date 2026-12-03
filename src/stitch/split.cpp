#include "cutpoly/engine.hpp"

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace cutpoly {
namespace {

struct RationalPoint2 {
  Rational x;
  Rational y;
};

RationalPoint2 asRational(const IntPoint& point) {
  return {Rational(point.x), Rational(point.y)};
}

bool insideHalfPlane(const RationalPoint2& point, char axis,
                     std::int64_t bound, bool keep_greater) {
  const Rational value = axis == 'x' ? point.x : point.y;
  const Rational limit(bound);
  if (keep_greater) return (value <=> limit) >= 0;
  return (value <=> limit) <= 0;
}

RationalPoint2 intersectHalfPlane(const RationalPoint2& start,
                                 const RationalPoint2& end, char axis,
                                 std::int64_t bound) {
  const Rational limit(bound);
  const Rational start_value = axis == 'x' ? start.x : start.y;
  const Rational end_value = axis == 'x' ? end.x : end.y;
  const Rational denominator = end_value - start_value;
  if ( denominator.isZero()) return start;
  const Rational t = (limit - start_value) / denominator;
  return {start.x + (end.x - start.x) * t,
          start.y + (end.y - start.y) * t};
}

/// Sutherland-Hodgman clip of one ring against one axis-aligned half plane.
std::vector<RationalPoint2> clipHalfPlane(std::vector<RationalPoint2> polygon,
                                          char axis, std::int64_t bound,
                                          bool keep_greater) {
  if (polygon.empty()) return polygon;
  std::vector<RationalPoint2> output;
  const std::size_t count = polygon.size();
  for (std::size_t i = 0; i < count; ++i) {
    const RationalPoint2& start = polygon[i];
    const RationalPoint2& end = polygon[(i + 1) % count];
    const bool start_inside =
        insideHalfPlane(start, axis, bound, keep_greater);
    const bool end_inside = insideHalfPlane(end, axis, bound, keep_greater);
    if (end_inside) {
      if (!start_inside) {
        output.push_back(intersectHalfPlane(start, end, axis, bound));
      }
      output.push_back(end);
    } else if (start_inside) {
      output.push_back(intersectHalfPlane(start, end, axis, bound));
    }
  }
  return output;
}

IntRing rationalRingToInteger(const std::vector<RationalPoint2>& ring,
                              const char* context) {
  IntRing result;
  result.reserve(ring.size());
  for (const RationalPoint2& point : ring) {
    if (!point.x.isInteger() || !point.y.isInteger()) {
      throw std::invalid_argument(
          std::string("split: cut line intersects ") + context +
          " at a non-integer coordinate; integer-only piece requests cannot "
          "represent the cut (use rational piece results directly)");
    }
    result.push_back({point.x.numerator().convert_to<std::int64_t>(),
                      point.y.numerator().convert_to<std::int64_t>()});
  }
  // Drop consecutive duplicates (including a repeated closing point).
  IntRing cleaned;
  for (const IntPoint& point : result) {
    if (cleaned.empty() || !(cleaned.back() == point)) cleaned.push_back(point);
  }
  if (cleaned.size() > 1 && cleaned.front() == cleaned.back()) cleaned.pop_back();
  return cleaned;
}

IntRing clipRingToRect(const IntRing& ring, const IntRect& domain) {
  std::vector<RationalPoint2> polygon;
  polygon.reserve(ring.size());
  for (const IntPoint& point : ring) polygon.push_back(asRational(point));

  polygon = clipHalfPlane(std::move(polygon), 'x', domain.min.x, true);
  polygon = clipHalfPlane(std::move(polygon), 'x', domain.max.x, false);
  polygon = clipHalfPlane(std::move(polygon), 'y', domain.min.y, true);
  polygon = clipHalfPlane(std::move(polygon), 'y', domain.max.y, false);
  if (polygon.size() < 3) return {};

  const IntRing clipped = rationalRingToInteger(polygon, "a ring edge");
  std::size_t distinct = 0;
  for (std::size_t i = 0; i < clipped.size(); ++i) {
    bool duplicate = false;
    for (std::size_t j = 0; j < i; ++j) {
      if (clipped[j] == clipped[i]) {
        duplicate = true;
        break;
      }
    }
    if (!duplicate) ++distinct;
  }
  if (distinct < 3) return {};
  return clipped;
}

Layer clipLayerToDomain(const Layer& layer, const IntRect& domain) {
  Layer clipped;
  clipped.fill_rule = layer.fill_rule;
  for (const IntRing& ring : layer.rings) {
    IntRing result = clipRingToRect(ring, domain);
    if (result.size() >= 3) clipped.rings.push_back(std::move(result));
  }
  return clipped;
}

IntRect requestBoundingRect(const Request& request) {
  bool initialized = false;
  IntRect bounds{{0, 0}, {0, 0}};
  const auto include = [&](const Layer& layer) {
    for (const IntRing& ring : layer.rings) {
      for (const IntPoint& point : ring) {
        if (!initialized) {
          bounds.min = point;
          bounds.max = point;
          initialized = true;
        } else {
          bounds.min.x = std::min(bounds.min.x, point.x);
          bounds.min.y = std::min(bounds.min.y, point.y);
          bounds.max.x = std::max(bounds.max.x, point.x);
          bounds.max.y = std::max(bounds.max.y, point.y);
        }
      }
    }
  };
  include(request.subject);
  include(request.clip);
  if (!initialized) {
    throw std::invalid_argument("split: request contains no ring coordinates");
  }
  return bounds;
}

}  // namespace

SplitPieces splitRequestAxis(const Request& request, char axis,
                             std::int64_t cut) {
  if (axis != 'x' && axis != 'y') {
    throw std::invalid_argument("split: axis must be 'x' (vertical seam) or "
                                "'y' (horizontal seam)");
  }
  const IntRect bounds = requestBoundingRect(request);
  IntRect left_domain;
  IntRect right_domain;
  SeamSpec seam;
  seam.id = "manual-seam";
  seam.piece_a = "left";
  seam.piece_b = "right";

  if (axis == 'x') {
    if (!(bounds.min.x < cut && cut < bounds.max.x)) {
      throw std::invalid_argument(
          "split: vertical cut x=" + std::to_string(cut) +
          " must lie strictly inside the request x range [" +
          std::to_string(bounds.min.x) + "," +
          std::to_string(bounds.max.x) + "]");
    }
    left_domain = {{bounds.min.x, bounds.min.y}, {cut, bounds.max.y}};
    right_domain = {{cut, bounds.min.y}, {bounds.max.x, bounds.max.y}};
    seam.a = {cut, bounds.min.y};
    seam.b = {cut, bounds.max.y};
  } else {
    if (!(bounds.min.y < cut && cut < bounds.max.y)) {
      throw std::invalid_argument(
          "split: horizontal cut y=" + std::to_string(cut) +
          " must lie strictly inside the request y range [" +
          std::to_string(bounds.min.y) + "," +
          std::to_string(bounds.max.y) + "]");
    }
    left_domain = {{bounds.min.x, bounds.min.y}, {bounds.max.x, cut}};
    right_domain = {{bounds.min.x, cut}, {bounds.max.x, bounds.max.y}};
    seam.a = {bounds.min.x, cut};
    seam.b = {bounds.max.x, cut};
  }

  SplitPieces split;
  split.original = request;
  split.left_domain = left_domain;
  split.right_domain = right_domain;
  split.seam = seam;
  split.left.operation = request.operation;
  split.right.operation = request.operation;
  split.left.subject = clipLayerToDomain(request.subject, left_domain);
  split.left.clip = clipLayerToDomain(request.clip, left_domain);
  split.right.subject = clipLayerToDomain(request.subject, right_domain);
  split.right.clip = clipLayerToDomain(request.clip, right_domain);
  return split;
}

StitchJob stitchJobFromSplit(const SplitPieces& split,
                            const std::string& seam_id) {
  StitchJob job;
  job.original_request = split.original;
  PieceSpec left;
  left.id = "left";
  left.domain = split.left_domain;
  left.request = split.left;
  PieceSpec right;
  right.id = "right";
  right.domain = split.right_domain;
  right.request = split.right;
  job.pieces.push_back(std::move(left));
  job.pieces.push_back(std::move(right));
  SeamSpec seam = split.seam;
  seam.id = seam_id;
  job.seams.push_back(std::move(seam));
  return job;
}

}  // namespace cutpoly

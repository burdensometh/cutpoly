#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace cutpoly::internal {
namespace {

bool pointLess(const RationalPoint& lhs, const RationalPoint& rhs) {
  if (lhs.x != rhs.x) return lhs.x < rhs.x;
  return lhs.y < rhs.y;
}

void removeCollinear(std::vector<RationalPoint>* ring) {
  if (ring->size() < 3) return;
  bool changed = true;
  while (changed && ring->size() >= 3) {
    changed = false;
    std::vector<RationalPoint> filtered;
    filtered.reserve(ring->size());
    for (std::size_t i = 0; i < ring->size(); ++i) {
      const auto& previous = (*ring)[(i + ring->size() - 1) % ring->size()];
      const auto& current = (*ring)[i];
      const auto& next = (*ring)[(i + 1) % ring->size()];
      if (current == previous || current == next ||
          cross(previous, current, next).isZero()) {
        changed = true;
        continue;
      }
      filtered.push_back(current);
    }
    ring->swap(filtered);
  }
}

void rotateCanonical(std::vector<RationalPoint>* ring) {
  if (ring->empty()) return;
  auto best = ring->begin();
  for (auto it = ring->begin() + 1; it != ring->end(); ++it) {
    if (pointLess(*it, *best)) best = it;
  }
  std::rotate(ring->begin(), best, ring->end());
}

bool contains(const std::vector<RationalPoint>& ring, long double x,
              long double y) {
  bool inside = false;
  for (std::size_t i = 0; i < ring.size(); ++i) {
    const auto& a = ring[i];
    const auto& b = ring[(i + 1) % ring.size()];
    const long double ax = a.x.toLongDouble();
    const long double ay = a.y.toLongDouble();
    const long double bx = b.x.toLongDouble();
    const long double by = b.y.toLongDouble();
    if ((ay > y) != (by > y)) {
      const long double at_x = ax + (y - ay) * (bx - ax) / (by - ay);
      if (at_x > x) inside = !inside;
    }
  }
  return inside;
}

long double absArea(const OutputRing& ring) {
  return std::fabs(ring.signed_double_area.toLongDouble());
}

}  // namespace

std::vector<OutputRing> normalize(
    std::vector<std::vector<RationalPoint>> rings) {
  std::vector<OutputRing> output;
  for (auto& ring : rings) {
    removeCollinear(&ring);
    if (ring.size() < 3) continue;
    Rational area = signedDoubleArea(ring);
    if (area.isZero()) continue;
    rotateCanonical(&ring);
    output.push_back({std::move(ring), area.sign() < 0, std::nullopt, area});
  }

  std::sort(output.begin(), output.end(), [](const OutputRing& lhs,
                                             const OutputRing& rhs) {
    if (lhs.hole != rhs.hole) return !lhs.hole;
    const auto& lp = lhs.points.front();
    const auto& rp = rhs.points.front();
    if (lp.x != rp.x) return lp.x < rp.x;
    if (lp.y != rp.y) return lp.y < rp.y;
    return absArea(lhs) > absArea(rhs);
  });

  for (std::size_t i = 0; i < output.size(); ++i) {
    if (!output[i].hole) continue;
    const auto& point = output[i].points.front();
    const long double x = point.x.toLongDouble();
    const long double y = point.y.toLongDouble();
    long double smallest_area = std::numeric_limits<long double>::infinity();
    for (std::size_t j = 0; j < output.size(); ++j) {
      if (output[j].hole) continue;
      if (!contains(output[j].points, x, y)) continue;
      const long double candidate_area = absArea(output[j]);
      if (candidate_area < smallest_area) {
        smallest_area = candidate_area;
        output[i].parent = j;
      }
    }
  }
  return output;
}

}  // namespace cutpoly::internal

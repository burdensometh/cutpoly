#include "internal.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>

namespace cutpoly::internal {
namespace {

bool pointLess(const RationalPoint& lhs, const RationalPoint& rhs) {
  if (lhs.x != rhs.x) return lhs.x < rhs.x;
  return lhs.y < rhs.y;
}

std::string edgeKey(const RationalPoint& first, const RationalPoint& second) {
  if (pointLess(second, first)) return pointKey(second) + "|" + pointKey(first);
  return pointKey(first) + "|" + pointKey(second);
}

struct PairIntersection {
  std::vector<RationalPoint> points;
  std::optional<ContactKind> contact_kind;
  std::optional<RationalPoint> overlap_end;
};

// Exact segment intersection over canonical Rational coordinates. Every
// endpoint of a projected layer is already an exact rational affine image of
// its integer input, so crossings, endpoint contacts and collinear overlaps
// are decided with rational predicates only: no rounding can turn a nearby
// but distinct edge into a contact.
PairIntersection intersect(const SourceSegment& first,
                           const SourceSegment& second) {
  const RationalPoint& a = first.a;
  const RationalPoint& b = first.b;
  const RationalPoint& c = second.a;
  const RationalPoint& d = second.b;

  const Rational rx = b.x - a.x;
  const Rational ry = b.y - a.y;
  const Rational sx = d.x - c.x;
  const Rational sy = d.y - c.y;
  const Rational qpx = c.x - a.x;
  const Rational qpy = c.y - a.y;
  const Rational denominator = rx * sy - ry * sx;  // cross(r, s)

  PairIntersection result;
  if (denominator.isZero()) {
    // Parallel lines. Cross(c-a, r) != 0 means the supporting lines differ.
    const Rational qpr = qpx * ry - qpy * rx;
    if (!qpr.isZero()) return result;

    // Collinear: keep exactly the endpoints that lie on both closed segments.
    std::vector<RationalPoint> shared;
    const RationalPoint candidates[] = {a, b, c, d};
    for (const RationalPoint& candidate : candidates) {
      if (pointOnSegment(candidate, a, b) &&
          pointOnSegment(candidate, c, d) &&
          std::find(shared.begin(), shared.end(), candidate) == shared.end()) {
        shared.push_back(candidate);
      }
    }
    if (shared.empty()) return result;

    // Order the shared points along the first segment's directed axis, using
    // the dominant coordinate exactly as the integer noder's axis rule.
    const Rational dx = b.x - a.x;
    const Rational dy = b.y - a.y;
    const Rational abs_dx = dx.sign() < 0 ? -dx : dx;
    const Rational abs_dy = dy.sign() < 0 ? -dy : dy;
    std::sort(shared.begin(), shared.end(),
              [&](const RationalPoint& lhs, const RationalPoint& rhs) {
                if (abs_dx >= abs_dy) {
                  if (dx.sign() >= 0) return lhs.x < rhs.x;
                  return lhs.x > rhs.x;
                }
                if (dy.sign() >= 0) return lhs.y < rhs.y;
                return lhs.y > rhs.y;
              });
    result.points.push_back(shared.front());
    if (shared.size() > 1 && !(shared.front() == shared.back())) {
      result.points.push_back(shared.back());
      result.contact_kind = ContactKind::CollinearOverlap;
      result.overlap_end = result.points.back();
    } else {
      result.contact_kind = ContactKind::EndpointTouch;
    }
    return result;
  }

  const Rational t_num = qpx * sy - qpy * sx;  // cross(c-a, s)
  const Rational u_num = qpx * ry - qpy * rx;  // cross(c-a, r)
  const Rational t = t_num / denominator;
  const Rational u = u_num / denominator;
  const Rational zero(0);
  const Rational one(1);
  if (t < zero || t > one || u < zero || u > one) return result;

  RationalPoint point{a.x + rx * t, a.y + ry * t};
  result.points.push_back(point);
  const bool t_endpoint = t == zero || t == one;
  const bool u_endpoint = u == zero || u == one;
  if (!t_endpoint && !u_endpoint) {
    result.contact_kind = ContactKind::ProperCrossing;
  } else if (t_endpoint != u_endpoint) {
    result.contact_kind = ContactKind::TJunction;
  } else {
    result.contact_kind = ContactKind::EndpointTouch;
  }
  return result;
}

void appendLayer(const RationalLayer& layer, std::size_t layer_index,
                 std::vector<SourceSegment>* segments) {
  for (std::size_t ring_index = 0; ring_index < layer.rings.size(); ++ring_index) {
    const auto& ring = layer.rings[ring_index];
    for (std::size_t edge = 0; edge < ring.size(); ++edge) {
      const RationalPoint& a = ring[edge];
      const RationalPoint& b = ring[(edge + 1) % ring.size()];
      if (a == b) continue;
      segments->push_back({a, b, layer_index, ring_index, edge, segments->size()});
    }
  }
}

}  // namespace

NodingResult node(const WorkingRequest& request) {
  NodingResult result;
  appendLayer(request.subject, 0, &result.sources);
  appendLayer(request.clip, 1, &result.sources);

  std::vector<std::vector<RationalPoint>> split_points(result.sources.size());
  for (const auto& source : result.sources) {
    split_points[source.id].push_back(source.a);
    split_points[source.id].push_back(source.b);
  }

  std::set<std::string> contact_keys;
  for (std::size_t i = 0; i < result.sources.size(); ++i) {
    for (std::size_t j = i + 1; j < result.sources.size(); ++j) {
      const auto& first = result.sources[i];
      const auto& second = result.sources[j];
      if (first.layer == second.layer && first.ring == second.ring) {
        const auto& layer = first.layer == 0 ? request.subject : request.clip;
        const auto ring_size = layer.rings[first.ring].size();
        const auto distance = first.edge > second.edge ? first.edge - second.edge
                                                        : second.edge - first.edge;
        if (distance == 1 || distance + 1 == ring_size) continue;
      }
      ++result.candidate_pairs;
      const PairIntersection found = intersect(first, second);
      if (found.points.empty()) continue;
      ++result.exact_intersections;
      for (const auto& point : found.points) {
        split_points[i].push_back(point);
        split_points[j].push_back(point);
      }
      if (found.contact_kind.has_value()) {
        std::string key = std::to_string(static_cast<int>(*found.contact_kind)) + ":" +
                          pointKey(found.points.front());
        if (found.overlap_end.has_value()) key += ":" + pointKey(*found.overlap_end);
        if (contact_keys.insert(key).second) {
          result.contacts.push_back({*found.contact_kind, found.points.front(),
                                     found.overlap_end, i, j});
        }
      }
    }
  }

  std::map<std::string, AtomicEdge> atoms;
  for (const auto& source : result.sources) {
    auto& points = split_points[source.id];
    const Rational dx = source.b.x - source.a.x;
    const Rational dy = source.b.y - source.a.y;
    const Rational abs_dx = dx.sign() < 0 ? -dx : dx;
    const Rational abs_dy = dy.sign() < 0 ? -dy : dy;
    std::sort(points.begin(), points.end(), [&](const RationalPoint& lhs,
                                                const RationalPoint& rhs) {
      if (abs_dx >= abs_dy) {
        if (dx.sign() >= 0) return lhs.x < rhs.x;
        return lhs.x > rhs.x;
      }
      if (dy.sign() >= 0) return lhs.y < rhs.y;
      return lhs.y > rhs.y;
    });
    points.erase(std::unique(points.begin(), points.end()), points.end());
    for (std::size_t i = 1; i < points.size(); ++i) {
      if (points[i - 1] == points[i]) continue;
      RationalPoint a = points[i - 1];
      RationalPoint b = points[i];
      if (pointLess(b, a)) std::swap(a, b);
      const std::string key = edgeKey(a, b);
      auto [it, inserted] = atoms.try_emplace(key, AtomicEdge{a, b, {}, 0});
      (void)inserted;
      it->second.source_segments.insert(source.id);
      it->second.layer_mask |= (1U << source.layer);
    }
  }
  result.edges.reserve(atoms.size());
  for (auto& [key, edge] : atoms) {
    (void)key;
    result.edges.push_back(std::move(edge));
  }
  return result;
}

}  // namespace cutpoly::internal

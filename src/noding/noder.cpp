#include "internal.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>

namespace cutpoly::internal {
namespace {

RationalPoint asRational(const IntPoint& point) {
  return {Rational(point.x), Rational(point.y)};
}

bool pointLess(const RationalPoint& lhs, const RationalPoint& rhs) {
  if (lhs.x != rhs.x) return lhs.x < rhs.x;
  return lhs.y < rhs.y;
}

std::string edgeKey(const RationalPoint& first, const RationalPoint& second) {
  if (pointLess(second, first)) return pointKey(second) + "|" + pointKey(first);
  return pointKey(first) + "|" + pointKey(second);
}

BigInt crossVector(const BigInt& ax, const BigInt& ay, const BigInt& bx,
                   const BigInt& by) {
  return ax * by - ay * bx;
}

struct PairIntersection {
  std::vector<RationalPoint> points;
  std::optional<ContactKind> contact_kind;
  std::optional<RationalPoint> overlap_end;
  // For a non-parallel pair, whether the intersection is an endpoint of the
  // first/second source segment (exact parameter comparisons).
  bool first_at_endpoint{false};
  bool second_at_endpoint{false};
};

PairIntersection intersect(const SourceSegment& first,
                           const SourceSegment& second) {
  const BigInt px = first.a.x;
  const BigInt py = first.a.y;
  const BigInt rx = BigInt(first.b.x) - first.a.x;
  const BigInt ry = BigInt(first.b.y) - first.a.y;
  const BigInt qx = second.a.x;
  const BigInt qy = second.a.y;
  const BigInt sx = BigInt(second.b.x) - second.a.x;
  const BigInt sy = BigInt(second.b.y) - second.a.y;
  const BigInt qpx = qx - px;
  const BigInt qpy = qy - py;
  const BigInt denominator = crossVector(rx, ry, sx, sy);
  const BigInt qpr = crossVector(qpx, qpy, rx, ry);

  PairIntersection result;
  if (denominator == 0) {
    if (qpr != 0) return result;
    std::vector<IntPoint> shared;
    const IntPoint candidates[] = {first.a, first.b, second.a, second.b};
    for (const auto& candidate : candidates) {
      if (pointOnSegment(candidate, first.a, first.b) &&
          pointOnSegment(candidate, second.a, second.b) &&
          std::find(shared.begin(), shared.end(), candidate) == shared.end()) {
        shared.push_back(candidate);
      }
    }
    if (shared.empty()) return result;
    std::sort(shared.begin(), shared.end(), [&](const IntPoint& lhs, const IntPoint& rhs) {
      const auto dx = BigInt(first.b.x) - first.a.x;
      const auto dy = BigInt(first.b.y) - first.a.y;
      if (abs(dx) >= abs(dy)) {
        if (first.b.x >= first.a.x) return lhs.x < rhs.x;
        return lhs.x > rhs.x;
      }
      if (first.b.y >= first.a.y) return lhs.y < rhs.y;
      return lhs.y > rhs.y;
    });
    result.points.push_back(asRational(shared.front()));
    if (shared.size() > 1 && shared.front() != shared.back()) {
      result.points.push_back(asRational(shared.back()));
      result.contact_kind = ContactKind::CollinearOverlap;
      result.overlap_end = result.points.back();
    } else {
      result.contact_kind = ContactKind::EndpointTouch;
    }
    // Canonicalize endpoint orientation so swapping the two source edges (or
    // the input layers) never flips the recorded overlap direction.
    if (result.points.size() > 1 && pointLess(result.points[1], result.points[0])) {
      std::swap(result.points[0], result.points[1]);
      result.overlap_end = result.points.back();
    }
    return result;
  }

  const BigInt t_num = crossVector(qpx, qpy, sx, sy);
  const BigInt u_num = crossVector(qpx, qpy, rx, ry);
  const Rational t(t_num, denominator);
  const Rational u(u_num, denominator);
  const Rational zero(0);
  const Rational one(1);
  if (t < zero || t > one || u < zero || u > one) return result;

  RationalPoint point{
      Rational(px, 1) + Rational(rx, 1) * t,
      Rational(py, 1) + Rational(ry, 1) * t,
  };
  result.points.push_back(point);
  const bool t_endpoint = t == zero || t == one;
  const bool u_endpoint = u == zero || u == one;
  result.first_at_endpoint = t_endpoint;
  result.second_at_endpoint = u_endpoint;
  if (!t_endpoint && !u_endpoint) {
    result.contact_kind = ContactKind::ProperCrossing;
  } else if (t_endpoint != u_endpoint) {
    result.contact_kind = ContactKind::TJunction;
  } else {
    result.contact_kind = ContactKind::EndpointTouch;
  }
  return result;
}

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

void appendLayer(const Layer& layer, std::size_t layer_index,
                 std::vector<SourceSegment>* segments) {
  for (std::size_t ring_index = 0; ring_index < layer.rings.size(); ++ring_index) {
    const auto& ring = layer.rings[ring_index];
    validateRing(ring, layer_index == 0 ? "subject" : "clip", ring_index);
    for (std::size_t edge = 0; edge < ring.size(); ++edge) {
      const IntPoint a = ring[edge];
      const IntPoint b = ring[(edge + 1) % ring.size()];
      if (a == b) continue;
      segments->push_back(
          {a, b, layer_index, ring_index, edge, segments->size()});
    }
  }
}

}  // namespace

NodingResult node(const Request& request) {
  NodingResult result;
  appendLayer(request.subject, 0, &result.sources);
  appendLayer(request.clip, 1, &result.sources);

  std::vector<std::vector<RationalPoint>> split_points(result.sources.size());
  for (const auto& source : result.sources) {
    split_points[source.id].push_back(asRational(source.a));
    split_points[source.id].push_back(asRational(source.b));
  }

  std::set<std::string> contact_keys;
  std::set<std::string> observation_keys;
  for (std::size_t i = 0; i < result.sources.size(); ++i) {
    for (std::size_t j = i + 1; j < result.sources.size(); ++j) {
      const auto& first = result.sources[i];
      const auto& second = result.sources[j];
      if (first.layer == second.layer && first.ring == second.ring) {
        const auto ring_size = (first.layer == 0 ? request.subject : request.clip)
                                   .rings[first.ring]
                                   .size();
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
      if (found.contact_kind == ContactKind::TJunction) {
        // Role is derived purely from exact endpoint/interior parameters, never
        // from pair enumeration order, so swapping layers or reversing rings
        // keeps hit vs terminating assignment stable.
        std::size_t hit_source = 0;
        std::size_t terminating_source = 0;
        if (found.first_at_endpoint && !found.second_at_endpoint) {
          terminating_source = first.id;
          hit_source = second.id;
        } else if (!found.first_at_endpoint && found.second_at_endpoint) {
          hit_source = first.id;
          terminating_source = second.id;
        } else {
          // Defensive: a T classification must have exactly one endpoint side.
          continue;
        }
        const RationalPoint& point = found.points.front();
        const std::string obs_key = pointKey(point) + "#h" +
                                    std::to_string(hit_source) + "#t" +
                                    std::to_string(terminating_source);
        if (observation_keys.insert(obs_key).second) {
          result.t_observations.push_back(
              {point, hit_source, terminating_source, obs_key});
        }
      }
    }
  }

  std::map<std::string, AtomicEdge> atoms;
  for (const auto& source : result.sources) {
    auto& points = split_points[source.id];
    std::sort(points.begin(), points.end(), [&](const RationalPoint& lhs,
                                                const RationalPoint& rhs) {
      const BigInt dx = BigInt(source.b.x) - source.a.x;
      const BigInt dy = BigInt(source.b.y) - source.a.y;
      if (abs(dx) >= abs(dy)) {
        if (dx >= 0) return lhs.x < rhs.x;
        return lhs.x > rhs.x;
      }
      if (dy >= 0) return lhs.y < rhs.y;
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

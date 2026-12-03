#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace cutpoly::internal {
namespace {

constexpr long double kBoundaryScale = 64.0L;

bool pointOnFloatingSegment(long double x, long double y, const IntPoint& a,
                            const IntPoint& b) {
  const long double ax = static_cast<long double>(a.x);
  const long double ay = static_cast<long double>(a.y);
  const long double bx = static_cast<long double>(b.x);
  const long double by = static_cast<long double>(b.y);
  const long double dx = bx - ax;
  const long double dy = by - ay;
  const long double px = x - ax;
  const long double py = y - ay;
  const long double cross_value = dx * py - dy * px;
  const long double magnitude = std::max({1.0L, std::fabs(dx), std::fabs(dy),
                                          std::fabs(px), std::fabs(py)});
  const long double tolerance =
      kBoundaryScale * std::numeric_limits<long double>::epsilon() * magnitude * magnitude;
  if (std::fabs(cross_value) > tolerance) return false;
  const long double dot = px * dx + py * dy;
  const long double length_squared = dx * dx + dy * dy;
  return dot >= -tolerance && dot <= length_squared + tolerance;
}

bool pointInBlockFloating(const Block& block, long double x, long double y,
                          bool* boundary) {
  bool parity = false;
  int winding = 0;
  bool on_boundary = false;

  for (const auto& ring : block.rings) {
    if (ring.size() < 2) continue;
    for (std::size_t i = 0; i < ring.size(); ++i) {
      const auto& a = ring[i];
      const auto& b = ring[(i + 1) % ring.size()];
      if (pointOnFloatingSegment(x, y, a, b)) on_boundary = true;

      const long double ay = static_cast<long double>(a.y);
      const long double by = static_cast<long double>(b.y);
      const bool crosses = (ay > y) != (by > y);
      if (crosses) {
        const long double ax = static_cast<long double>(a.x);
        const long double bx = static_cast<long double>(b.x);
        const long double intersection_x = ax + (y - ay) * (bx - ax) / (by - ay);
        if (intersection_x > x) parity = !parity;
      }

      if (ay <= y && by > y) {
        const long double side =
            (static_cast<long double>(b.x) - a.x) * (y - ay) -
            (by - ay) * (x - static_cast<long double>(a.x));
        if (side > 0) ++winding;
      } else if (ay > y && by <= y) {
        const long double side =
            (static_cast<long double>(b.x) - a.x) * (y - ay) -
            (by - ay) * (x - static_cast<long double>(a.x));
        if (side < 0) --winding;
      }
    }
  }

  if (boundary != nullptr) *boundary = on_boundary;
  switch (block.fill_rule) {
    case FillRule::EvenOdd:
      return parity;
    case FillRule::NonZero:
      return winding != 0;
    case FillRule::Positive:
      return winding > 0;
    case FillRule::Negative:
      return winding < 0;
  }
  return false;
}

}  // namespace

bool pointInLayer(const Layer& layer, long double x, long double y,
                  bool* boundary) {
  bool inside = false;
  bool on_boundary = false;
  for (const auto& block : layer.blocks) {
    bool block_boundary = false;
    if (pointInBlockFloating(block, x, y, &block_boundary)) inside = true;
    on_boundary = on_boundary || block_boundary;
  }
  if (boundary != nullptr) *boundary = on_boundary;
  return inside;
}

namespace {

bool pointInBlockExact(const Block& block, const RationalPoint& point,
                       bool* boundary) {
  bool parity = false;
  int winding = 0;
  bool on_boundary = false;

  for (const auto& ring : block.rings) {
    if (ring.size() < 2) continue;
    for (std::size_t i = 0; i < ring.size(); ++i) {
      const auto& ia = ring[i];
      const auto& ib = ring[(i + 1) % ring.size()];
      const RationalPoint a{Rational(ia.x), Rational(ia.y)};
      const RationalPoint b{Rational(ib.x), Rational(ib.y)};
      const Rational side = cross(a, b, point);
      if (side.isZero() && pointOnSegment(point, a, b)) on_boundary = true;

      const bool crosses = (a.y > point.y) != (b.y > point.y);
      if (crosses) {
        const Rational at_x =
            a.x + (point.y - a.y) * (b.x - a.x) / (b.y - a.y);
        if (at_x > point.x) parity = !parity;
      }

      if (a.y <= point.y && b.y > point.y) {
        if (side.sign() > 0) ++winding;
      } else if (a.y > point.y && b.y <= point.y) {
        if (side.sign() < 0) --winding;
      }
    }
  }

  if (boundary != nullptr) *boundary = on_boundary;
  switch (block.fill_rule) {
    case FillRule::EvenOdd:
      return parity;
    case FillRule::NonZero:
      return winding != 0;
    case FillRule::Positive:
      return winding > 0;
    case FillRule::Negative:
      return winding < 0;
  }
  return false;
}

}  // namespace

bool pointInLayerExact(const Layer& layer, const RationalPoint& point,
                       bool* boundary) {
  bool inside = false;
  bool on_boundary = false;
  for (const auto& block : layer.blocks) {
    bool block_boundary = false;
    if (pointInBlockExact(block, point, &block_boundary)) inside = true;
    on_boundary = on_boundary || block_boundary;
  }
  if (boundary != nullptr) *boundary = on_boundary;
  return inside;
}

bool pointInResult(const std::vector<OutputRing>& rings, long double x,
                   long double y, bool* boundary) {
  bool inside = false;
  bool on_boundary = false;
  for (const auto& output : rings) {
    const auto& ring = output.points;
    for (std::size_t i = 0; i < ring.size(); ++i) {
      const auto& a = ring[i];
      const auto& b = ring[(i + 1) % ring.size()];
      const long double ax = a.x.toLongDouble();
      const long double ay = a.y.toLongDouble();
      const long double bx = b.x.toLongDouble();
      const long double by = b.y.toLongDouble();
      const long double dx = bx - ax;
      const long double dy = by - ay;
      const long double cross_value = dx * (y - ay) - dy * (x - ax);
      const long double tolerance = 64.0L * std::numeric_limits<long double>::epsilon() *
                                    std::max(1.0L, std::fabs(dx) + std::fabs(dy));
      if (std::fabs(cross_value) <= tolerance &&
          x >= std::min(ax, bx) - tolerance && x <= std::max(ax, bx) + tolerance &&
          y >= std::min(ay, by) - tolerance && y <= std::max(ay, by) + tolerance) {
        on_boundary = true;
      }
      if ((ay > y) != (by > y)) {
        const long double intersection_x = ax + (y - ay) * dx / (by - ay);
        if (intersection_x > x) inside = !inside;
      }
    }
  }
  if (boundary != nullptr) *boundary = on_boundary;
  return inside;
}

bool booleanValue(Operation operation, bool subject, bool clip) {
  switch (operation) {
    case Operation::Union:
      return subject || clip;
    case Operation::Intersection:
      return subject && clip;
    case Operation::Difference:
      return subject && !clip;
    case Operation::Xor:
      return subject != clip;
  }
  return false;
}

LayerEdgeClassification classifyLayerEdgePoint(const Layer& layer,
                                               const RationalPoint& point) {
  LayerEdgeClassification result;
  for (const auto& block : layer.blocks) {
    for (const auto& ring : block.rings) {
      if (ring.size() < 2) continue;
      for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto& ia = ring[i];
        const auto& ib = ring[(i + 1) % ring.size()];
        const RationalPoint a{Rational(ia.x), Rational(ia.y)};
        const RationalPoint b{Rational(ib.x), Rational(ib.y)};
        if (!cross(a, b, point).isZero() || !pointOnSegment(point, a, b)) {
          continue;
        }
        result.on_edge = true;
        const Rational dx = b.x - a.x;
        const Rational dy = b.y - a.y;
        if (dx.isZero() && dy.isZero()) continue;
        // Nudge the sample point into the edge interior: at a vertex the
        // perpendicular offset would run exactly along an adjacent edge and
        // never leave the boundary.
        const Rational nudge(1, 1 << 20);
        RationalPoint sample{point.x + dx * nudge, point.y + dy * nudge};
        if (!pointOnSegment(sample, a, b)) {
          sample = RationalPoint{point.x - dx * nudge, point.y - dy * nudge};
        }
        const Rational absolute_dx = dx.sign() < 0 ? -dx : dx;
        const Rational absolute_dy = dy.sign() < 0 ? -dy : dy;
        Rational divisor =
            (absolute_dx + absolute_dy + Rational(1)) * Rational(1 << 20);
        bool left = false;
        bool right = false;
        for (int attempt = 0; attempt < 16; ++attempt) {
          const RationalPoint left_point{sample.x - dy / divisor,
                                         sample.y + dx / divisor};
          const RationalPoint right_point{sample.x + dy / divisor,
                                          sample.y - dx / divisor};
          bool left_boundary = false;
          bool right_boundary = false;
          left = pointInLayerExact(layer, left_point, &left_boundary);
          right = pointInLayerExact(layer, right_point, &right_boundary);
          if (!left_boundary && !right_boundary) break;
          divisor = divisor * Rational(2);
        }
        if (left != right) {
          result.true_boundary = true;
        } else if (left) {
          result.internal_edge = true;
        }
      }
    }
  }
  return result;
}

std::string fillSummary(const std::vector<FillRule>& fills) {
  if (fills.empty()) return toString(FillRule::EvenOdd);
  if (fills.size() == 1) return toString(fills.front());
  std::string summary = "mixed(";
  for (std::size_t i = 0; i < fills.size(); ++i) {
    if (i != 0) summary += ",";
    summary += toString(fills[i]);
  }
  summary += ")";
  return summary;
}

}  // namespace cutpoly::internal

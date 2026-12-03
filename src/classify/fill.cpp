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

}  // namespace

bool pointInLayer(const Layer& layer, long double x, long double y,
                  bool* boundary) {
  bool parity = false;
  int winding = 0;
  bool on_boundary = false;

  for (const auto& ring : layer.rings) {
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
  switch (layer.fill_rule) {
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

bool pointInLayerExact(const Layer& layer, const RationalPoint& point,
                       bool* boundary) {
  bool parity = false;
  int winding = 0;
  bool on_boundary = false;

  for (const auto& ring : layer.rings) {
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
  switch (layer.fill_rule) {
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

bool pointInRationalLayerExact(const RationalLayer& layer,
                               const RationalPoint& point, bool* boundary) {
  bool parity = false;
  int winding = 0;
  bool on_boundary = false;

  for (const auto& ring : layer.rings) {
    if (ring.size() < 2) continue;
    for (std::size_t i = 0; i < ring.size(); ++i) {
      const RationalPoint& a = ring[i];
      const RationalPoint& b = ring[(i + 1) % ring.size()];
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
  switch (layer.fill_rule) {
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

bool pointInRationalLayerFloating(const RationalLayer& layer, long double x,
                                 long double y, bool* boundary) {
  bool parity = false;
  int winding = 0;
  bool on_boundary = false;

  for (const auto& ring : layer.rings) {
    if (ring.size() < 2) continue;
    for (std::size_t i = 0; i < ring.size(); ++i) {
      const RationalPoint& a = ring[i];
      const RationalPoint& b = ring[(i + 1) % ring.size()];
      const long double ax = a.x.toLongDouble();
      const long double ay = a.y.toLongDouble();
      const long double bx = b.x.toLongDouble();
      const long double by = b.y.toLongDouble();
      const long double dx = bx - ax;
      const long double dy = by - ay;
      const long double px = x - ax;
      const long double py = y - ay;
      const long double cross_value = dx * py - dy * px;
      const long double magnitude =
          std::max({1.0L, std::fabs(dx), std::fabs(dy), std::fabs(px),
                    std::fabs(py)});
      const long double tolerance =
          kBoundaryScale * std::numeric_limits<long double>::epsilon() *
          magnitude * magnitude;
      if (std::fabs(cross_value) <= tolerance &&
          x >= std::min(ax, bx) - tolerance &&
          x <= std::max(ax, bx) + tolerance &&
          y >= std::min(ay, by) - tolerance &&
          y <= std::max(ay, by) + tolerance) {
        on_boundary = true;
      }

      const bool crosses = (ay > y) != (by > y);
      if (crosses) {
        const long double intersection_x =
            ax + (y - ay) * (bx - ax) / (by - ay);
        if (intersection_x > x) parity = !parity;
      }

      const long double side = dx * (y - ay) - dy * (x - ax);
      if (ay <= y && by > y) {
        if (side > 0) ++winding;
      } else if (ay > y && by <= y) {
        if (side < 0) --winding;
      }
    }
  }

  if (boundary != nullptr) *boundary = on_boundary;
  switch (layer.fill_rule) {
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

}  // namespace cutpoly::internal

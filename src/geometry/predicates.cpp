#include "internal.hpp"

#include <algorithm>
#include <cmath>

namespace cutpoly::internal {

int orientation(const IntPoint& a, const IntPoint& b, const IntPoint& c) {
  const BigInt abx = BigInt(b.x) - a.x;
  const BigInt aby = BigInt(b.y) - a.y;
  const BigInt acx = BigInt(c.x) - a.x;
  const BigInt acy = BigInt(c.y) - a.y;
  const BigInt value = abx * acy - aby * acx;
  if (value < 0) return -1;
  if (value > 0) return 1;
  return 0;
}

bool pointOnSegment(const IntPoint& point, const IntPoint& a, const IntPoint& b) {
  if (orientation(a, b, point) != 0) return false;
  return point.x >= std::min(a.x, b.x) && point.x <= std::max(a.x, b.x) &&
         point.y >= std::min(a.y, b.y) && point.y <= std::max(a.y, b.y);
}

bool pointOnSegment(const RationalPoint& point, const RationalPoint& a,
                    const RationalPoint& b) {
  if (!cross(a, b, point).isZero()) return false;
  const auto min_x = a.x < b.x ? a.x : b.x;
  const auto max_x = a.x < b.x ? b.x : a.x;
  const auto min_y = a.y < b.y ? a.y : b.y;
  const auto max_y = a.y < b.y ? b.y : a.y;
  return point.x >= min_x && point.x <= max_x && point.y >= min_y &&
         point.y <= max_y;
}

long double ringArea(const IntRing& ring) {
  BigInt twice_area = 0;
  for (std::size_t i = 0; i < ring.size(); ++i) {
    const auto& a = ring[i];
    const auto& b = ring[(i + 1) % ring.size()];
    twice_area += BigInt(a.x) * b.y - BigInt(b.x) * a.y;
  }
  return twice_area.convert_to<long double>() / 2.0L;
}

}  // namespace cutpoly::internal

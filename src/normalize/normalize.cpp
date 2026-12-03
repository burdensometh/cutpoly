#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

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

long double absArea(const OutputRing& ring) {
  return std::fabs(ring.signed_double_area.toLongDouble());
}

// A hole is a shell-minus-something nested inside a shell. The direct
// parent of a hole is the *smallest* shell that contains it. "Contains"
// here is exact: a hole vertex lies strictly inside its parent shell and,
// because holes never touch other result boundaries, that vertex is a valid
// probe. Smaller enclosing shells are preferred even if they are themselves
// holes' host shells; the smallest enclosing shell is the geometrically
// direct parent regardless of ordering or distant components.
bool shellContainsHole(const OutputRing& shell, const OutputRing& hole) {
  for (const auto& vertex : hole.points) {
    bool on_shell_boundary = false;
    for (std::size_t i = 0; i < shell.points.size() && !on_shell_boundary; ++i) {
      const auto& a = shell.points[i];
      const auto& b = shell.points[(i + 1) % shell.points.size()];
      if (cross(a, b, vertex).isZero() &&
          pointOnSegment(vertex, a, b)) {
        on_shell_boundary = true;
      }
    }
    if (on_shell_boundary) continue;
    if (ringContainsPoint(shell.points, vertex)) return true;
  }
  return false;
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
    const std::string id = ringIdentity(ring);
    output.push_back({std::move(ring), area.sign() < 0, std::nullopt, area, id});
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

  // Holes are matched to the smallest enclosing shell. Shells that are
  // themselves nested inside a hole (solid islands) are still candidate
  // parents when they enclose the hole's probe point.
  for (std::size_t i = 0; i < output.size(); ++i) {
    if (!output[i].hole) continue;
    std::optional<std::size_t> parent;
    long double smallest_area = std::numeric_limits<long double>::infinity();
    for (std::size_t j = 0; j < output.size(); ++j) {
      if (output[j].hole) continue;
      const long double candidate_area = absArea(output[j]);
      if (candidate_area >= smallest_area) continue;
      if (!shellContainsHole(output[j], output[i])) continue;
      smallest_area = candidate_area;
      parent = j;
    }
    output[i].parent = parent;
  }
  return output;
}

}  // namespace cutpoly::internal

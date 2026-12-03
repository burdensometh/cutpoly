#include "internal.hpp"

#include <algorithm>
#include <map>
#include <vector>

namespace cutpoly::internal {
namespace {

// A boundary edge oriented so lo.y <= hi.y, retaining the original ring
// direction so winding signs can be reconstructed exactly.
struct SweepEdge {
  RationalPoint lo;
  RationalPoint hi;
  bool upward;  // true if the ring traverses lo -> hi, false for hi -> lo
};

struct Crossing {
  Rational x;
  int winding_delta;  // signed contribution when the crossing is to the right
};

// One precomputed horizontal slice at an exact probe y.  Every non-horizontal
// edge crossing the half-open vertical span [lo.y, hi.y) contributes exactly
// one rational x coordinate, so a shared vertex is counted once.  All probes
// sharing that y reuse the slice instead of rescanning every ring edge.
struct RowSlice {
  std::vector<Crossing> crossings;       // sorted by x
  std::vector<Rational> boundary_x;      // sorted, unique crossing columns
  std::vector<SweepEdge> crossing_edges; // non-horizontal edges spanning y
  std::vector<SweepEdge> horizontal_edges; // edges lying exactly on the row

  void sort() {
    std::sort(crossings.begin(), crossings.end(),
              [](const Crossing& lhs, const Crossing& rhs) {
                return lhs.x < rhs.x;
              });
    std::sort(boundary_x.begin(), boundary_x.end());
    boundary_x.erase(std::unique(boundary_x.begin(), boundary_x.end()),
                     boundary_x.end());
  }
};

// Exact horizontal sweep classifier over a fixed set of closed rings.  It is
// independent of the production edge selector: membership is recomputed from
// raw ring geometry with exact rational crossing coordinates and the same
// half-open winding/parity rules as the direct point-in-polygon predicates.
class SweepClassifier final : public PointSweep {
 public:
  SweepClassifier(std::vector<std::vector<RationalPoint>> rings,
                  FillRule fill_rule)
      : fill_rule_(fill_rule) {
    rings_.reserve(rings.size());
    std::size_t edge_capacity = 0;
    for (auto& ring : rings) edge_capacity += ring.size();
    for (auto& ring : rings) rings_.push_back(std::move(ring));
    edges_.reserve(edge_capacity);
    for (const auto& ring : rings_) {
      for (std::size_t i = 0; i < ring.size(); ++i) {
        const RationalPoint& a = ring[i];
        const RationalPoint& b = ring[(i + 1) % ring.size()];
        if (a == b) continue;
        if (a.y <= b.y) {
          edges_.push_back({a, b, true});
        } else {
          edges_.push_back({b, a, false});
        }
      }
    }
  }

  bool contains(const RationalPoint& point, bool* on_boundary) override {
    const RowSlice& slice = sliceFor(point.y);

    bool boundary = false;

    // Non-horizontal edges: only a probe sharing a crossing column can lie on
    // one, which keeps the exact segment test rare.
    if (!slice.boundary_x.empty()) {
      const auto candidate =
          std::lower_bound(slice.boundary_x.begin(), slice.boundary_x.end(),
                           point.x);
      if (candidate != slice.boundary_x.end() && *candidate == point.x) {
        for (const SweepEdge& edge : slice.crossing_edges) {
          if (pointOnSegment(point, edge.lo, edge.hi)) {
            boundary = true;
            break;
          }
        }
      }
    }

    // Horizontal edges on this row: a probe is on the edge when its x is
    // within the (closed) endpoint span; its y already equals the row line.
    if (!boundary) {
      for (const SweepEdge& edge : slice.horizontal_edges) {
        const Rational low_x =
            edge.lo.x < edge.hi.x ? edge.lo.x : edge.hi.x;
        const Rational high_x =
            edge.lo.x < edge.hi.x ? edge.hi.x : edge.lo.x;
        if (point.x >= low_x && point.x <= high_x) {
          boundary = true;
          break;
        }
      }
    }

    // Right-crossing accumulation, matching the direct winding predicate.
    // Crossings are sorted by x, so the first entry strictly greater than the
    // probe's x is a logarithmic lower_bound; everything after it is to the
    // right and contributes its signed winding delta and one parity toggle.
    int winding = 0;
    std::size_t right_crossings = 0;
    const auto first_right = std::upper_bound(
        slice.crossings.begin(), slice.crossings.end(), point.x,
        [](const Rational& x, const Crossing& crossing) {
          return x < crossing.x;
        });
    for (auto it = first_right; it != slice.crossings.end(); ++it) {
      winding += it->winding_delta;
      ++right_crossings;
    }

    if (on_boundary != nullptr) *on_boundary = boundary;
    switch (fill_rule_) {
      case FillRule::EvenOdd:
        return (right_crossings & 1U) != 0;
      case FillRule::NonZero:
        return winding != 0;
      case FillRule::Positive:
        return winding > 0;
      case FillRule::Negative:
        return winding < 0;
    }
    return false;
  }

 private:
  const RowSlice& sliceFor(const Rational& y) {
    auto found = cache_.find(y);
    if (found != cache_.end()) return found->second;

    RowSlice slice;
    for (const SweepEdge& edge : edges_) {
      const bool horizontal = edge.lo.y == edge.hi.y;
      if (horizontal) {
        if (edge.lo.y == y) slice.horizontal_edges.push_back(edge);
        continue;
      }
      // Half-open span [lo.y, hi.y) so a shared vertex is counted once.
      if (y < edge.lo.y || y >= edge.hi.y) continue;
      const Rational dx = edge.hi.x - edge.lo.x;
      const Rational dy = edge.hi.y - edge.lo.y;
      const Rational at_x = edge.lo.x + (y - edge.lo.y) * dx / dy;
      // For an upward ring edge a crossing to the right contributes +1; for a
      // downward ring edge it contributes -1 (the direct winding rule).
      const int delta = edge.upward ? +1 : -1;
      slice.crossings.push_back({at_x, delta});
      slice.crossing_edges.push_back(edge);
      slice.boundary_x.push_back(at_x);
    }
    slice.sort();
    auto inserted = cache_.emplace(y, std::move(slice));
    return inserted.first->second;
  }

  std::vector<std::vector<RationalPoint>> rings_;
  std::vector<SweepEdge> edges_;
  std::map<Rational, RowSlice> cache_;
  FillRule fill_rule_;
};

}  // namespace

PointSweep* makeLayerSweep(const Layer& layer) {
  std::vector<std::vector<RationalPoint>> rings;
  rings.reserve(layer.rings.size());
  for (const auto& ring : layer.rings) {
    std::vector<RationalPoint> points;
    points.reserve(ring.size());
    for (const auto& point : ring) {
      points.push_back({Rational(point.x), Rational(point.y)});
    }
    rings.push_back(std::move(points));
  }
  return new SweepClassifier(std::move(rings), layer.fill_rule);
}

PointSweep* makeResultSweep(const std::vector<OutputRing>& output_rings) {
  std::vector<std::vector<RationalPoint>> rings;
  rings.reserve(output_rings.size());
  for (const auto& ring : output_rings) rings.push_back(ring.points);
  // Output shells are CCW and holes CW; signed winding over all rings yields
  // the result region directly, equivalent to a non-zero rule.
  return new SweepClassifier(std::move(rings), FillRule::NonZero);
}

}  // namespace cutpoly::internal

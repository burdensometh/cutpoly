#include "internal.hpp"

#include <algorithm>
#include <deque>
#include <memory>
#include <vector>

namespace cutpoly::internal {
namespace {

// One boundary segment, either from an input layer (the reference) or from
// the engine output under test.  All coordinates are exact rationals.
struct OracleEdge {
  RationalPoint a;
  RationalPoint b;
};

struct Cell {
  std::size_t ix;
  std::size_t iy;
  std::size_t depth;
  // Edges whose open segment crosses this cell's open interior.  Inherited
  // (and re-tested) from the parent so every edge is scanned only once.
  std::vector<std::size_t> edges;
};

// Exact orientation-aware point-in-set test over the engine's rational
// result rings.  Shells are CCW and holes CW by construction, so the signed
// winding sum over every ring is nonzero exactly inside the result region;
// a pure parity rule would wrongly count hole interiors as covered.
bool pointInResultExactImpl(const std::vector<OutputRing>& rings,
                            const RationalPoint& point, bool* boundary) {
  int winding = 0;
  bool on_boundary = false;
  for (const auto& output : rings) {
    const auto& ring = output.points;
    for (std::size_t i = 0; i < ring.size(); ++i) {
      const auto& a = ring[i];
      const auto& b = ring[(i + 1) % ring.size()];
      // Cheap exact row filter: an edge wholly strictly above or below the
      // probe cannot cross its horizontal line and cannot contain it.
      if ((a.y > point.y && b.y > point.y) ||
          (a.y < point.y && b.y < point.y)) {
        continue;
      }
      const Rational side = cross(a, b, point);
      if (side.isZero() && pointOnSegment(point, a, b)) {
        on_boundary = true;
      }
      if (a.y <= point.y && b.y > point.y) {
        if (side.sign() > 0) ++winding;
      } else if (a.y > point.y && b.y <= point.y) {
        if (side.sign() < 0) --winding;
      }
    }
  }
  if (boundary != nullptr) *boundary = on_boundary;
  return winding != 0;
}

// Exact open-interior segment/open-rectangle intersection.  Contacts on the
// cell boundary alone return false: a boundary aligned with a dyadic grid
// line must not keep the cell ambiguous forever.
bool segmentCrossesCell(const OracleEdge& edge, Rational x0, Rational y0,
                        Rational x1, Rational y1) {
  const Rational dx = edge.b.x - edge.a.x;
  const Rational dy = edge.b.y - edge.a.y;
  Rational t_low(0);
  Rational t_high(1);

  auto slab = [&](Rational origin, Rational direction, Rational low,
                  Rational high) -> bool {
    if (direction.isZero()) {
      // No parameter freedom on this axis: the constant coordinate must lie
      // strictly inside the slab for the open segment to enter the open
      // cell.  An edge running along a grid line is assigned to neither
      // neighbouring cell here; the cells it separates are still uniform and
      // adjudicated exactly by their centers, whose winding flips correctly.
      return origin > low && origin < high;
    }
    Rational t_a = (low - origin) / direction;
    Rational t_b = (high - origin) / direction;
    if (t_a > t_b) std::swap(t_a, t_b);
    if (t_a > t_low) t_low = t_a;
    if (t_b < t_high) t_high = t_b;
    return t_low < t_high;
  };

  return slab(edge.a.x, dx, x0, x1) && slab(edge.a.y, dy, y0, y1);
}

// Sutherland-Hodgman clip against the open half-plane cross(a,b,p) >= 0.
// Points on the supporting line are kept, so the two complementary clips
// share the zero-area line and their areas sum to the polygon area.
std::vector<RationalPoint> clipHalfPlane(const std::vector<RationalPoint>& cell,
                                         const RationalPoint& a,
                                         const RationalPoint& b) {
  std::vector<RationalPoint> output;
  output.reserve(cell.size() * 2);
  for (std::size_t i = 0; i < cell.size(); ++i) {
    const RationalPoint& start = cell[i];
    const RationalPoint& end = cell[(i + 1) % cell.size()];
    const Rational start_side = cross(a, b, start);
    const Rational end_side = cross(a, b, end);
    const bool start_in = start_side >= Rational(0);
    const bool end_in = end_side >= Rational(0);
    if (start_in != end_in) {
      const Rational denominator = start_side - end_side;
      const Rational t = start_side / denominator;
      output.push_back({start.x + t * (end.x - start.x),
                        start.y + t * (end.y - start.y)});
    }
    if (end_in) output.push_back(end);
  }
  return output;
}

Rational centroidCoordinate(const std::vector<RationalPoint>& polygon,
                            bool x_coordinate) {
  Rational sum(0);
  for (const auto& point : polygon) sum = sum + (x_coordinate ? point.x : point.y);
  return sum / Rational(static_cast<std::int64_t>(polygon.size()));
}

// Floor of a rational as a signed 64-bit value (all values here are bounded
// by the input coordinate range plus dyadic grid offsets).
std::int64_t floorRational(const Rational& value) {
  const BigInt n = value.numerator();
  const BigInt& d = value.denominator();
  BigInt q = n / d;
  const BigInt r = n % d;
  if (r != 0 && n < 0) q -= 1;
  return q.convert_to<std::int64_t>();
}

}  // namespace

bool pointInResultExact(const std::vector<OutputRing>& rings,
                        const RationalPoint& point, bool* boundary) {
  return pointInResultExactImpl(rings, point, boundary);
}

AdaptiveCoverage adaptiveVerify(const Request& request, const Result& result,
                                const AdaptiveLimits& limits) {
  AdaptiveCoverage report;
  report.verdict = AdaptiveVerdict::Inconclusive;

  long double min_x = 0;
  long double max_x = 0;
  long double min_y = 0;
  long double max_y = 0;
  bool initialized = false;
  const auto include = [&](const Layer& layer) {
    for (const auto& ring : layer.rings) {
      for (const auto& point : ring) {
        const long double x = static_cast<long double>(point.x);
        const long double y = static_cast<long double>(point.y);
        if (!initialized) {
          min_x = max_x = x;
          min_y = max_y = y;
          initialized = true;
        } else {
          min_x = std::min(min_x, x);
          max_x = std::max(max_x, x);
          min_y = std::min(min_y, y);
          max_y = std::max(max_y, y);
        }
      }
    }
  };
  include(request.subject);
  include(request.clip);
  if (!initialized || min_x == max_x || min_y == max_y) {
    // Degenerate or empty geometry has no two-dimensional coverage to audit.
    report.verdict = result.rings.empty() ? AdaptiveVerdict::Confirmed
                                          : AdaptiveVerdict::Refuted;
    report.definite_disagreements = result.rings.empty() ? 0 : 1;
    return report;
  }

  const Rational origin_x(static_cast<std::int64_t>(min_x));
  const Rational origin_y(static_cast<std::int64_t>(min_y));
  const Rational span_x =
      Rational(static_cast<std::int64_t>(max_x)) - origin_x;
  const Rational span_y =
      Rational(static_cast<std::int64_t>(max_y)) - origin_y;

  // Exact engine area is the final reference.
  Rational exact_double_area;
  for (const auto& ring : result.rings) {
    exact_double_area = exact_double_area + ring.signed_double_area;
  }
  const Rational exact_area = exact_double_area / Rational(2);

  std::vector<OracleEdge> edges;
  const auto add_layer = [&](const Layer& layer) {
    for (const auto& ring : layer.rings) {
      for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto& p = ring[i];
        const auto& q = ring[(i + 1) % ring.size()];
        if (p == q) continue;
        edges.push_back({{Rational(p.x), Rational(p.y)},
                         {Rational(q.x), Rational(q.y)}});
      }
    }
  };
  add_layer(request.subject);
  add_layer(request.clip);
  for (const auto& ring : result.rings) {
    for (std::size_t i = 0; i < ring.points.size(); ++i) {
      const auto& p = ring.points[i];
      const auto& q = ring.points[(i + 1) % ring.points.size()];
      if (p == q) continue;
      edges.push_back({p, q});
    }
  }

  // Shared exact sweep classifiers: every distinct probe row is computed once
  // and reused, so point adjudication is logarithmic in the crossing count.
  std::unique_ptr<PointSweep> subject_sweep(makeLayerSweep(request.subject));
  std::unique_ptr<PointSweep> clip_sweep(makeLayerSweep(request.clip));
  std::unique_ptr<PointSweep> result_sweep(makeResultSweep(result.rings));

  std::size_t root_resolution = limits.root_resolution;
  if (root_resolution < 2) root_resolution = 2;
  report.root_cells = root_resolution * root_resolution;

  // Doubled-area accumulators: exact rational, converted only at the end.
  Rational inside_double_area(0);
  Rational unresolved_double_area(0);

  std::deque<Cell> pending;
  std::size_t visited = 0;
  std::size_t subdivisions = 0;
  std::size_t uniform_cells = 0;
  std::size_t split_cells = 0;
  std::size_t unresolved_cells = 0;
  std::size_t boundary_points_skipped = 0;
  std::size_t definite_disagreements = 0;
  bool budget_exhausted = false;
  bool depth_limit_reached = false;

  const auto cell_bounds = [&](const Cell& cell,
                               std::array<Rational, 4>* bounds) {
    const BigInt grid = BigInt(1) << static_cast<unsigned>(cell.depth);
    const Rational width_x =
        Rational(span_x.numerator(),
                 span_x.denominator() * grid * BigInt(root_resolution));
    const Rational width_y =
        Rational(span_y.numerator(),
                 span_y.denominator() * grid * BigInt(root_resolution));
    (*bounds)[0] = origin_x +
                   width_x * Rational(static_cast<std::int64_t>(cell.ix));
    (*bounds)[1] = origin_y +
                   width_y * Rational(static_cast<std::int64_t>(cell.iy));
    (*bounds)[2] = (*bounds)[0] + width_x;
    (*bounds)[3] = (*bounds)[1] + width_y;
  };

  const auto cell_center = [&](const std::array<Rational, 4>& bounds) {
    return RationalPoint{(bounds[0] + bounds[2]) / Rational(2),
                         (bounds[1] + bounds[3]) / Rational(2)};
  };

  const auto cell_double_area = [&](const std::array<Rational, 4>& bounds) {
    return (bounds[2] - bounds[0]) * (bounds[3] - bounds[1]) * Rational(2);
  };

  // Adjudicates one exact point using the shared sweep classifiers.  The
  // returned value is the *output's* coverage so callers can accumulate the
  // independently measured result area; reference-vs-output agreement is
  // tracked separately as a definite disagreement.  Boundary points are
  // undecidable and must be skipped rather than guessed.
  const auto classify_point = [&](const RationalPoint& point,
                                  bool* undecidable) -> bool {
    bool subject_boundary = false;
    bool clip_boundary = false;
    bool result_boundary = false;
    const bool subject =
        subject_sweep->contains(point, &subject_boundary);
    const bool clip = clip_sweep->contains(point, &clip_boundary);
    const bool actual = result_sweep->contains(point, &result_boundary);
    const bool expected = booleanValue(request.operation, subject, clip);
    *undecidable =
        subject_boundary || clip_boundary || result_boundary;
    if (!*undecidable && expected != actual) ++definite_disagreements;
    return actual;
  };

  // Build root cells and assign every edge to the root cells its open
  // segment crosses.  Each edge is scanned against the grid exactly once.
  std::vector<std::vector<std::size_t>> root_edge_lists(
      root_resolution * root_resolution);
  for (std::size_t edge_id = 0; edge_id < edges.size(); ++edge_id) {
    const auto& edge = edges[edge_id];
    const Rational low_x =
        edge.a.x < edge.b.x ? edge.a.x : edge.b.x;
    const Rational high_x = edge.a.x < edge.b.x ? edge.b.x : edge.a.x;
    const Rational low_y =
        edge.a.y < edge.b.y ? edge.a.y : edge.b.y;
    const Rational high_y = edge.a.y < edge.b.y ? edge.b.y : edge.a.y;
    const Rational root_width_x = span_x / Rational(
        static_cast<std::int64_t>(root_resolution));
    const Rational root_width_y = span_y / Rational(
        static_cast<std::int64_t>(root_resolution));
    std::int64_t ix0 = floorRational((low_x - origin_x) / root_width_x);
    std::int64_t ix1 = floorRational((high_x - origin_x) / root_width_x);
    std::int64_t iy0 = floorRational((low_y - origin_y) / root_width_y);
    std::int64_t iy1 = floorRational((high_y - origin_y) / root_width_y);
    ix0 = std::max<std::int64_t>(0, ix0);
    iy0 = std::max<std::int64_t>(0, iy0);
    ix1 = std::min<std::int64_t>(
        static_cast<std::int64_t>(root_resolution) - 1, ix1);
    iy1 = std::min<std::int64_t>(
        static_cast<std::int64_t>(root_resolution) - 1, iy1);
    for (std::int64_t ix = ix0; ix <= ix1; ++ix) {
      for (std::int64_t iy = iy0; iy <= iy1; ++iy) {
        const Rational x0 = origin_x + root_width_x * Rational(ix);
        const Rational y0 = origin_y + root_width_y * Rational(iy);
        if (segmentCrossesCell(edge, x0, y0, x0 + root_width_x,
                               y0 + root_width_y)) {
          root_edge_lists[static_cast<std::size_t>(ix) * root_resolution +
                          static_cast<std::size_t>(iy)]
              .push_back(edge_id);
        }
      }
    }
  }
  for (std::size_t ix = 0; ix < root_resolution; ++ix) {
    for (std::size_t iy = 0; iy < root_resolution; ++iy) {
      pending.push_back(
          {ix, iy, 0,
           std::move(root_edge_lists[ix * root_resolution + iy])});
    }
  }

  while (!pending.empty()) {
    Cell cell = std::move(pending.front());
    pending.pop_front();
    ++visited;
    std::array<Rational, 4> bounds;
    cell_bounds(cell, &bounds);
    const Rational cell_area2 = cell_double_area(bounds);

    if (cell.edges.empty()) {
      // No boundary crosses the open interior: the whole cell is uniform.
      const RationalPoint center = cell_center(bounds);
      bool undecidable = false;
      const bool covered = classify_point(center, &undecidable);
      if (undecidable) {
        // Defensive: an edge outside the crossing list still touches the
        // center.  Skip rather than guess.
        ++unresolved_cells;
        ++boundary_points_skipped;
        unresolved_double_area = unresolved_double_area + cell_area2;
      } else {
        ++uniform_cells;
        if (covered) inside_double_area = inside_double_area + cell_area2;
      }
      continue;
    }

    // A leaf cut by edges that all lie on one supporting line has a single
    // straight boundary regardless of how many source/result segments share
    // it (the output edge typically overlaps its source edge).  Resolve it
    // exactly by clipping the cell on that line.  Leaves with several
    // distinct lines contain a vertex or a true crossing and subdivide.
    const OracleEdge& first = edges[cell.edges.front()];
    bool all_collinear = true;
    for (std::size_t k = 1; k < cell.edges.size(); ++k) {
      const OracleEdge& other = edges[cell.edges[k]];
      if (!cross(first.a, first.b, other.a).isZero() ||
          !cross(first.a, first.b, other.b).isZero()) {
        all_collinear = false;
        break;
      }
    }
    if (all_collinear) {
      const OracleEdge& edge = first;
      const std::vector<RationalPoint> rectangle = {
          {bounds[0], bounds[1]}, {bounds[2], bounds[1]},
          {bounds[2], bounds[3]}, {bounds[0], bounds[3]}};
      const auto positive = clipHalfPlane(rectangle, edge.a, edge.b);
      const auto negative = clipHalfPlane(rectangle, edge.b, edge.a);
      const Rational pos_area2 = signedDoubleArea(positive);
      const Rational neg_area2 = signedDoubleArea(negative);
      bool resolved = true;
      Rational resolved_inside2(0);
      const auto resolve_piece = [&](const std::vector<RationalPoint>& piece,
                                     Rational piece_area2) {
        if (piece.size() < 3 || piece_area2 <= Rational(0)) return;
        const RationalPoint probe{centroidCoordinate(piece, true),
                                  centroidCoordinate(piece, false)};
        bool undecidable = false;
        const bool covered = classify_point(probe, &undecidable);
        if (undecidable) {
          resolved = false;
          return;
        }
        if (covered) resolved_inside2 = resolved_inside2 + piece_area2;
      };
      resolve_piece(positive, pos_area2);
      resolve_piece(negative, neg_area2);
      if (resolved) {
        ++split_cells;
        inside_double_area = inside_double_area + resolved_inside2;
      } else {
        ++unresolved_cells;
        unresolved_double_area = unresolved_double_area + cell_area2;
      }
      continue;
    }

    // Multiple crossing edges: subdivide while the budget and depth allow.
    if (cell.depth >= limits.max_depth) {
      depth_limit_reached = true;
      ++unresolved_cells;
      unresolved_double_area = unresolved_double_area + cell_area2;
      continue;
    }
    if (visited + pending.size() + 3 >= limits.cell_budget) {
      // Refusing the subdivision: this cell and every cell still queued are
      // beyond the resource cap, so all of them remain unadjudicated.
      budget_exhausted = true;
      ++unresolved_cells;
      unresolved_double_area = unresolved_double_area + cell_area2;
      while (!pending.empty()) {
        Cell queued = std::move(pending.front());
        pending.pop_front();
        std::array<Rational, 4> queued_bounds;
        cell_bounds(queued, &queued_bounds);
        ++unresolved_cells;
        unresolved_double_area =
            unresolved_double_area + cell_double_area(queued_bounds);
      }
      break;
    }

    ++subdivisions;
    const std::size_t child_ix = cell.ix * 2;
    const std::size_t child_iy = cell.iy * 2;
    for (std::size_t quadrant = 0; quadrant < 4; ++quadrant) {
      const std::size_t qx = child_ix + (quadrant % 2);
      const std::size_t qy = child_iy + (quadrant / 2);
      const BigInt child_grid =
          BigInt(1) << static_cast<unsigned>(cell.depth + 1);
      const Rational width_x =
          Rational(span_x.numerator(),
                   span_x.denominator() * child_grid * BigInt(root_resolution));
      const Rational width_y =
          Rational(span_y.numerator(),
                   span_y.denominator() * child_grid * BigInt(root_resolution));
      const Rational x0 = origin_x + width_x * Rational(
          static_cast<std::int64_t>(qx));
      const Rational y0 = origin_y + width_y * Rational(
          static_cast<std::int64_t>(qy));
      std::vector<std::size_t> child_edges;
      child_edges.reserve(cell.edges.size());
      for (const std::size_t edge_id : cell.edges) {
        if (segmentCrossesCell(edges[edge_id], x0, y0,
                               x0 + width_x, y0 + width_y)) {
          child_edges.push_back(edge_id);
        }
      }
      pending.push_back({qx, qy, cell.depth + 1, std::move(child_edges)});
    }
  }

  // Safety net: cells still queued when the traversal ends (for example the
  // budget path drains the queue above, so this is normally empty) remain
  // unadjudicated and contribute to the upper coverage bound.
  while (!pending.empty()) {
    Cell cell = std::move(pending.front());
    pending.pop_front();
    std::array<Rational, 4> bounds;
    cell_bounds(cell, &bounds);
    ++unresolved_cells;
    unresolved_double_area =
        unresolved_double_area + cell_double_area(bounds);
  }

  const Rational lower_area = inside_double_area / Rational(2);
  const Rational upper_area =
      (inside_double_area + unresolved_double_area) / Rational(2);
  const Rational gap_area = unresolved_double_area / Rational(2);

  report.coverage_lower = lower_area.toLongDouble();
  report.coverage_upper = upper_area.toLongDouble();
  report.exact_area = exact_area.toLongDouble();
  report.visited_cells = visited;
  report.subdivisions = subdivisions;
  report.uniform_cells = uniform_cells;
  report.split_cells = split_cells;
  report.unresolved_cells = unresolved_cells;
  report.boundary_points_skipped = boundary_points_skipped;
  report.definite_disagreements = definite_disagreements;
  report.cell_budget_exhausted = budget_exhausted;
  report.depth_limit_reached = depth_limit_reached;

  // A single definite point disagreement refutes the output outright.
  if (definite_disagreements != 0) {
    report.verdict = AdaptiveVerdict::Refuted;
    return report;
  }

  // The exact engine area is the final reference: it must lie within the
  // independently accumulated rational bounds.  A long double slack only
  // covers the final conversion of the rational bounds, never a real gap.
  const long double slack =
      64.0L * std::numeric_limits<long double>::epsilon() *
      std::max({1.0L, std::fabs(report.coverage_lower),
                std::fabs(report.coverage_upper),
                std::fabs(report.exact_area),
                span_x.toLongDouble() * span_y.toLongDouble()});
  if (report.exact_area < report.coverage_lower - slack ||
      report.exact_area > report.coverage_upper + slack) {
    report.verdict = AdaptiveVerdict::Refuted;
    return report;
  }

  // Conclusive only when the remaining unadjudicated strip is negligible
  // relative to the audited region.  An undecided gap is never a pass.
  constexpr long double kInconclusiveTolerance = 1.0e-12L;
  const long double gap_fraction =
      gap_area.toLongDouble() /
      std::max(1.0L, span_x.toLongDouble() * span_y.toLongDouble());
  if (gap_fraction <= kInconclusiveTolerance) {
    report.verdict = AdaptiveVerdict::Confirmed;
  } else {
    report.verdict = AdaptiveVerdict::Inconclusive;
  }
  return report;
}

}  // namespace cutpoly::internal

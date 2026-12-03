#include "cutpoly/engine.hpp"
#include "internal.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cutpoly {
namespace {

using internal::DirectedEdge;

const Rational& axisCoordinate(const RationalPoint& point, char along) {
  return along == 'x' ? point.x : point.y;
}

RationalPoint pointOnSeam(const SeamSpec& seam, char along,
                          const Rational& coordinate) {
  // `along` is the coordinate that varies along the seam; the other
  // coordinate is the constant seam line coordinate.
  if (along == 'x') return {coordinate, Rational(seam.a.y)};
  return {Rational(seam.a.x), coordinate};
}

bool rationalLess(const Rational& lhs, const Rational& rhs) {
  return (lhs <=> rhs) < 0;
}

bool pointLessExact(const RationalPoint& lhs, const RationalPoint& rhs) {
  if (lhs.x != rhs.x) return lhs.x < rhs.x;
  return lhs.y < rhs.y;
}

/// Same undirected edge key ordering as the noding atom map, so that the
/// kernel's deterministic boundary stitcher sees the merged edges in the
/// same canonical order as a one-shot noding run.
std::string canonicalEdgeKey(const RationalPoint& a, const RationalPoint& b) {
  const RationalPoint& first = pointLessExact(a, b) ? a : b;
  const RationalPoint& second = pointLessExact(a, b) ? b : a;
  return pointKey(first) + "|" + pointKey(second);
}

struct SeamGeometry {
  const SeamSpec* spec;
  char along;  // 'x' for a horizontal seam, 'y' for a vertical seam
  Rational low;
  Rational high;
  RationalPoint line_a;
  RationalPoint line_b;
  std::size_t piece_a;
  std::size_t piece_b;
};

struct SeamEdgeRef {
  std::size_t piece;
  Rational interval_low;
  Rational interval_high;
  bool increasing;  // directed ring edge follows the increasing seam axis
  std::size_t seam;
};

struct ClassifiedEdge {
  RationalPoint a;
  RationalPoint b;
  bool seam{false};
  std::size_t seam_index{};
  Rational along_low;
  Rational along_high;
  bool increasing{true};
};

struct IntervalDecision {
  RationalPoint lo;
  RationalPoint hi;
  SeamIntervalAction action{SeamIntervalAction::Absent};
};

[[noreturn]] void stitchError(const std::string& message) {
  throw std::invalid_argument("stitch: " + message);
}

void validateJob(const StitchJob& job, std::vector<SeamGeometry>* geometries) {
  if (job.pieces.size() < 2) {
    stitchError("at least two cut pieces are required");
  }

  std::unordered_map<std::string, std::size_t> piece_index;
  piece_index.reserve(job.pieces.size() * 2);
  std::set<std::string> piece_ids;
  for (std::size_t i = 0; i < job.pieces.size(); ++i) {
    const PieceSpec& piece = job.pieces[i];
    if (piece.id.empty()) stitchError("piece at index " + std::to_string(i) +
                                      " has an empty id");
    if (!piece_ids.insert(piece.id).second) {
      stitchError("duplicate piece id '" + piece.id + "'");
    }
    piece_index.emplace(piece.id, i);
    const IntRect& domain = piece.domain;
    if (!(domain.min.x < domain.max.x && domain.min.y < domain.max.y)) {
      stitchError("piece '" + piece.id +
                  "' has an invalid coordinate domain rectangle");
    }
  }

  const Request& baseline = job.pieces.front().request;
  for (std::size_t i = 1; i < job.pieces.size(); ++i) {
    const Request& request = job.pieces[i].request;
    const std::string& id = job.pieces[i].id;
    if (request.operation != baseline.operation) {
      stitchError("piece '" + id + "' uses operation " +
                  toString(request.operation) +
                  " but piece '" + job.pieces.front().id + "' uses " +
                  toString(baseline.operation));
    }
    if (request.subject.fill_rule != baseline.subject.fill_rule) {
      stitchError("piece '" + id + "' subject fill rule disagrees with the "
                                  "first piece");
    }
    if (request.clip.fill_rule != baseline.clip.fill_rule) {
      stitchError("piece '" + id + "' clip fill rule disagrees with the first "
                                  "piece");
    }
    if (job.pieces[i].result.has_value()) {
      const Result& result = *job.pieces[i].result;
      if (result.operation != request.operation ||
          result.subject_fill != request.subject.fill_rule ||
          result.clip_fill != request.clip.fill_rule) {
        stitchError("piece '" + id + "' result metadata does not match its "
                                    "request");
      }
    }
  }

  // Piece domains must have disjoint interiors: adjacent rectangles may share
  // boundary segments but never overlap in area.
  for (std::size_t i = 0; i < job.pieces.size(); ++i) {
    for (std::size_t j = i + 1; j < job.pieces.size(); ++j) {
      const IntRect& di = job.pieces[i].domain;
      const IntRect& dj = job.pieces[j].domain;
      const bool overlap_x =
          std::max(di.min.x, dj.min.x) < std::min(di.max.x, dj.max.x);
      const bool overlap_y =
          std::max(di.min.y, dj.min.y) < std::min(di.max.y, dj.max.y);
      if (overlap_x && overlap_y) {
        stitchError("domains of pieces '" + job.pieces[i].id + "' and '" +
                    job.pieces[j].id + "' overlap");
      }
    }
  }

  if (job.options.validate_domain_bounds) {
    for (const PieceSpec& piece : job.pieces) {
      if (!piece.result.has_value()) continue;
      const Rational min_x(piece.domain.min.x);
      const Rational max_x(piece.domain.max.x);
      const Rational min_y(piece.domain.min.y);
      const Rational max_y(piece.domain.max.y);
      for (const OutputRing& ring : piece.result->rings) {
        for (const RationalPoint& point : ring.points) {
          if ((point.x <=> min_x) < 0 || (point.x <=> max_x) > 0 ||
              (point.y <=> min_y) < 0 || (point.y <=> max_y) > 0) {
            stitchError("piece '" + piece.id + "' result contains point " +
                        pointKey(point) + " outside its coordinate domain [" +
                        std::to_string(piece.domain.min.x) + "," +
                        std::to_string(piece.domain.max.x) + "] x [" +
                        std::to_string(piece.domain.min.y) + "," +
                        std::to_string(piece.domain.max.y) + "]");
          }
        }
      }
    }
  }

  if (job.seams.empty()) stitchError("at least one seam is required");
  std::set<std::string> seam_ids;
  geometries->reserve(job.seams.size());
  for (const SeamSpec& seam : job.seams) {
    if (seam.id.empty()) stitchError("a seam has an empty id");
    if (!seam_ids.insert(seam.id).second) {
      stitchError("duplicate seam id '" + seam.id + "'");
    }
    const auto index_a = piece_index.find(seam.piece_a);
    const auto index_b = piece_index.find(seam.piece_b);
    if (index_a == piece_index.end()) {
      stitchError("seam '" + seam.id + "' references unknown piece '" +
                  seam.piece_a + "'");
    }
    if (index_b == piece_index.end()) {
      stitchError("seam '" + seam.id + "' references unknown piece '" +
                  seam.piece_b + "'");
    }
    const std::size_t ia = index_a->second;
    const std::size_t ib = index_b->second;
    if (ia == ib) {
      stitchError("seam '" + seam.id + "' must join two distinct pieces");
    }

    const IntRect& da = job.pieces[ia].domain;
    const IntRect& db = job.pieces[ib].domain;
    const bool vertical = seam.a.x == seam.b.x;
    const bool horizontal = seam.a.y == seam.b.y;
    if (!vertical && !horizontal) {
      stitchError("seam '" + seam.id + "' is not axis aligned");
    }
    if (seam.a == seam.b) {
      stitchError("seam '" + seam.id + "' has zero length");
    }

    char along;
    Rational low;
    Rational high;
    if (vertical) {
      along = 'y';
      const std::int64_t k = seam.a.x;
      if (seam.b.x != k) stitchError("seam '" + seam.id + "' endpoints differ "
                                                    "on x for a vertical seam");
      const std::int64_t seam_low_y = std::min(seam.a.y, seam.b.y);
      const std::int64_t seam_high_y = std::max(seam.a.y, seam.b.y);
      const std::int64_t common_low_y = std::max(da.min.y, db.min.y);
      const std::int64_t common_high_y = std::min(da.max.y, db.max.y);
      if (!(common_low_y < common_high_y)) {
        stitchError("seam '" + seam.id + "' pieces share no positive-length "
                                        "edge");
      }
      if (seam_low_y != common_low_y || seam_high_y != common_high_y) {
        stitchError("seam '" + seam.id + "' segment [" +
                    std::to_string(seam_low_y) + "," +
                    std::to_string(seam_high_y) + "] does not match the "
                    "shared domain edge [" + std::to_string(common_low_y) +
                    "," + std::to_string(common_high_y) + "] at x=" +
                    std::to_string(k));
      }
      const bool a_on_right = da.max.x == k && da.min.x < k;
      const bool a_on_left = da.min.x == k && da.max.x > k;
      const bool b_on_right = db.max.x == k && db.min.x < k;
      const bool b_on_left = db.min.x == k && db.max.x > k;
      if (!((a_on_right && b_on_left) || (a_on_left && b_on_right))) {
        stitchError("seam '" + seam.id + "' line x=" + std::to_string(k) +
                    " is not the shared boundary of domains '" + seam.piece_a +
                    "' and '" + seam.piece_b + "'");
      }
      low = Rational(seam_low_y);
      high = Rational(seam_high_y);
    } else {
      along = 'x';
      const std::int64_t k = seam.a.y;
      if (seam.b.y != k) stitchError("seam '" + seam.id + "' endpoints differ "
                                                   "on y for a horizontal seam");
      const std::int64_t seam_low_x = std::min(seam.a.x, seam.b.x);
      const std::int64_t seam_high_x = std::max(seam.a.x, seam.b.x);
      const std::int64_t common_low_x = std::max(da.min.x, db.min.x);
      const std::int64_t common_high_x = std::min(da.max.x, db.max.x);
      if (!(common_low_x < common_high_x)) {
        stitchError("seam '" + seam.id + "' pieces share no positive-length "
                                        "edge");
      }
      if (seam_low_x != common_low_x || seam_high_x != common_high_x) {
        stitchError("seam '" + seam.id + "' segment [" +
                    std::to_string(seam_low_x) + "," +
                    std::to_string(seam_high_x) + "] does not match the "
                    "shared domain edge [" + std::to_string(common_low_x) +
                    "," + std::to_string(common_high_x) + "] at y=" +
                    std::to_string(k));
      }
      const bool a_on_top = da.max.y == k && da.min.y < k;
      const bool a_on_bottom = da.min.y == k && da.max.y > k;
      const bool b_on_top = db.max.y == k && db.min.y < k;
      const bool b_on_bottom = db.min.y == k && db.max.y > k;
      if (!((a_on_top && b_on_bottom) || (a_on_bottom && b_on_top))) {
        stitchError("seam '" + seam.id + "' line y=" + std::to_string(k) +
                    " is not the shared boundary of domains '" + seam.piece_a +
                    "' and '" + seam.piece_b + "'");
      }
      low = Rational(seam_low_x);
      high = Rational(seam_high_x);
    }

    geometries->push_back({&seam, along, low, high,
                           {Rational(seam.a.x), Rational(seam.a.y)},
                           {Rational(seam.b.x), Rational(seam.b.y)}, ia, ib});
  }
}

bool edgeOnSeamLine(const RationalPoint& a, const RationalPoint& b,
                    const SeamGeometry& geometry) {
  return cross(geometry.line_a, geometry.line_b, a).isZero() &&
         cross(geometry.line_a, geometry.line_b, b).isZero();
}

StitchReport runStitch(const StitchJob& job) {
  std::vector<SeamGeometry> geometries;
  validateJob(job, &geometries);

  Engine engine;
  std::vector<Result> results;
  results.reserve(job.pieces.size());
  for (const PieceSpec& piece : job.pieces) {
    if (piece.result.has_value()) {
      Result result = *piece.result;
      if (job.options.verify_piece_digests) {
        const Result fresh = engine.overlay(piece.request);
        if (fresh.digest != result.digest) {
          stitchError("piece '" + piece.id +
                      "' supplied result digest does not match a fresh "
                      "overlay of its request");
        }
      }
      results.push_back(std::move(result));
    } else {
      results.push_back(engine.overlay(piece.request));
    }
  }

  // Pass 1: classify every ring edge against the declared seams.
  std::vector<std::vector<std::vector<ClassifiedEdge>>> classified(
      results.size());
  std::vector<SeamEdgeRef> seam_edges;
  std::vector<std::vector<std::size_t>> seam_edge_ids(geometries.size());

  for (std::size_t piece_index = 0; piece_index < results.size();
       ++piece_index) {
    const Result& result = results[piece_index];
    classified[piece_index].resize(result.rings.size());
    for (std::size_t ring_index = 0; ring_index < result.rings.size();
         ++ring_index) {
      const std::vector<RationalPoint>& points =
          result.rings[ring_index].points;
      auto& ring_edges = classified[piece_index][ring_index];
      ring_edges.reserve(points.size());
      for (std::size_t edge_index = 0; edge_index < points.size();
           ++edge_index) {
        const RationalPoint& a = points[edge_index];
        const RationalPoint& b = points[(edge_index + 1) % points.size()];
        if (a == b) continue;

        ClassifiedEdge classified_edge;
        classified_edge.a = a;
        classified_edge.b = b;

        std::optional<std::size_t> matched_seam;
        for (std::size_t seam_index = 0; seam_index < geometries.size();
             ++seam_index) {
          const SeamGeometry& geometry = geometries[seam_index];
          if (!edgeOnSeamLine(a, b, geometry)) continue;

          const Rational ca = axisCoordinate(a, geometry.along);
          const Rational cb = axisCoordinate(b, geometry.along);
          const Rational edge_low = ca < cb ? ca : cb;
          const Rational edge_high = ca < cb ? cb : ca;
          // Collinear but disjoint from the declared segment: an outer
          // domain-edge portion, not part of this seam identity.
          if ((edge_high <=> geometry.low) < 0 ||
              (edge_low <=> geometry.high) > 0) {
            continue;
          }
          if ((edge_low <=> geometry.low) < 0 ||
              (edge_high <=> geometry.high) > 0) {
            stitchError("result edge of piece '" + job.pieces[piece_index].id +
                        "' on seam '" + geometry.spec->id +
                        "' extends beyond the declared seam segment");
          }
          if (piece_index != geometry.piece_a &&
              piece_index != geometry.piece_b) {
            stitchError("result edge on seam '" + geometry.spec->id +
                        "' belongs to piece '" +
                        job.pieces[piece_index].id +
                        "' which is not a seam endpoint");
          }
          if (matched_seam.has_value()) {
            stitchError("result edge matches multiple declared seams");
          }
          matched_seam = seam_index;

          classified_edge.seam = true;
          classified_edge.seam_index = seam_index;
          classified_edge.along_low = edge_low;
          classified_edge.along_high = edge_high;
          classified_edge.increasing = (cb <=> ca) > 0;

          SeamEdgeRef ref;
          ref.piece = piece_index;
          ref.interval_low = edge_low;
          ref.interval_high = edge_high;
          ref.increasing = classified_edge.increasing;
          ref.seam = seam_index;
          const std::size_t edge_id = seam_edges.size();
          seam_edges.push_back(std::move(ref));
          seam_edge_ids[seam_index].push_back(edge_id);
        }

        ring_edges.push_back(std::move(classified_edge));
      }
    }
  }

  // Pass 2: partition every seam into atomic intervals and decide the fate
  // of each interval from the coverage of the two adjacent pieces.
  std::vector<SeamReport> seam_reports(geometries.size());
  std::vector<std::vector<IntervalDecision>> decisions(geometries.size());
  std::vector<std::vector<Rational>> seam_coordinates(geometries.size());

  for (std::size_t seam_index = 0; seam_index < geometries.size();
       ++seam_index) {
    const SeamGeometry& geometry = geometries[seam_index];
    SeamReport& report = seam_reports[seam_index];
    report.id = geometry.spec->id;
    report.piece_a = geometry.spec->piece_a;
    report.piece_b = geometry.spec->piece_b;

    std::vector<Rational> coordinates;
    coordinates.push_back(geometry.low);
    coordinates.push_back(geometry.high);
    for (std::size_t edge_id : seam_edge_ids[seam_index]) {
      const SeamEdgeRef& edge = seam_edges[edge_id];
      coordinates.push_back(edge.interval_low);
      coordinates.push_back(edge.interval_high);
    }
    std::sort(coordinates.begin(), coordinates.end(), rationalLess);
    coordinates.erase(std::unique(coordinates.begin(), coordinates.end(),
                                   [](const Rational& x, const Rational& y) {
                                     return x == y;
                                   }),
                       coordinates.end());
    seam_coordinates[seam_index] = coordinates;

    for (std::size_t interval_index = 0;
         interval_index + 1 < coordinates.size(); ++interval_index) {
      const Rational& coordinate_low = coordinates[interval_index];
      const Rational& coordinate_high = coordinates[interval_index + 1];
      const Rational midpoint =
          (coordinate_low + coordinate_high) / Rational(2);

      const SeamEdgeRef* cover_a = nullptr;
      const SeamEdgeRef* cover_b = nullptr;
      for (std::size_t edge_id : seam_edge_ids[seam_index]) {
        const SeamEdgeRef& edge = seam_edges[edge_id];
        const bool covers =
            (edge.interval_low <=> midpoint) <= 0 &&
            (midpoint <=> edge.interval_high) <= 0;
        if (!covers) continue;
        const SeamEdgeRef** target = nullptr;
        if (edge.piece == geometry.piece_a) {
          target = &cover_a;
        } else if (edge.piece == geometry.piece_b) {
          target = &cover_b;
        } else {
          continue;  // validated earlier
        }
        if (*target != nullptr && (*target)->increasing != edge.increasing) {
          stitchError("conflicting seam edge orientations on seam '" +
                      report.id + "'");
        }
        *target = &edge;
      }

      const bool coverage_a = cover_a != nullptr;
      const bool coverage_b = cover_b != nullptr;
      IntervalDecision decision;
      decision.lo = pointOnSeam(*geometry.spec, geometry.along,
                                coordinate_low);
      decision.hi = pointOnSeam(*geometry.spec, geometry.along,
                                coordinate_high);

      SeamIntervalReport interval_report;
      interval_report.lo = decision.lo;
      interval_report.hi = decision.hi;
      interval_report.coverage_a = coverage_a;
      interval_report.coverage_b = coverage_b;

      if (coverage_a && coverage_b) {
        decision.action = SeamIntervalAction::Canceled;
        interval_report.action = SeamIntervalAction::Canceled;
        ++report.canceled_intervals;
      } else if (coverage_a) {
        decision.action = SeamIntervalAction::KeepA;
        interval_report.action = SeamIntervalAction::KeepA;
        ++report.retained_intervals;
      } else if (coverage_b) {
        decision.action = SeamIntervalAction::KeepB;
        interval_report.action = SeamIntervalAction::KeepB;
        ++report.retained_intervals;
      } else {
        decision.action = SeamIntervalAction::Absent;
        interval_report.action = SeamIntervalAction::Absent;
      }
      decisions[seam_index].push_back(std::move(decision));
      report.intervals.push_back(std::move(interval_report));
    }
  }

  // Pass 3: emit the surviving directed boundary segments. Non-seam ring
  // edges keep their proven orientation; seam parent edges are subdivided
  // into the atomic intervals and only the intervals that survive the
  // cancellation rule are emitted, oriented along the parent ring edge.
  std::vector<DirectedEdge> merged_edges;
  for (std::size_t piece_index = 0; piece_index < results.size();
       ++piece_index) {
    for (std::size_t ring_index = 0;
         ring_index < classified[piece_index].size(); ++ring_index) {
      for (const ClassifiedEdge& edge : classified[piece_index][ring_index]) {
        if (!edge.seam) {
          merged_edges.push_back({edge.a, edge.b, 0});
          continue;
        }

        const std::size_t seam_index = edge.seam_index;
        const SeamGeometry& geometry = geometries[seam_index];
        const auto& coordinates = seam_coordinates[seam_index];
        auto coordinate_index = [&](const Rational& coordinate) {
          std::size_t index = 0;
          while (index < coordinates.size() &&
                 coordinates[index] != coordinate) {
            ++index;
          }
          if (index >= coordinates.size()) {
            stitchError("internal seam partition lookup failed");
          }
          return index;
        };
        const std::size_t low_index = coordinate_index(edge.along_low);
        const std::size_t high_index = coordinate_index(edge.along_high);
        if (low_index >= high_index) {
          stitchError("internal seam partition range is empty");
        }

        const std::size_t piece_side =
            (piece_index == geometry.piece_a) ? 0 : 1;
        auto emitDecision = [&](const IntervalDecision& decision,
                                bool forward) {
          const bool keep =
              (piece_side == 0 &&
               decision.action == SeamIntervalAction::KeepA) ||
              (piece_side == 1 &&
               decision.action == SeamIntervalAction::KeepB);
          if (!keep) return;
          if (forward) {
            merged_edges.push_back({decision.lo, decision.hi, 0});
          } else {
            merged_edges.push_back({decision.hi, decision.lo, 0});
          }
        };
        if (edge.increasing) {
          for (std::size_t k = low_index; k < high_index; ++k) {
            emitDecision(decisions[seam_index][k], true);
          }
        } else {
          for (std::size_t k = high_index; k > low_index; --k) {
            emitDecision(decisions[seam_index][k - 1], false);
          }
        }
      }
    }
  }

  // Pass 4: assemble the merged cycles with the kernel's own stitcher.
  // Canonical key ordering makes the deterministic angle continuation at
  // point-contact junctions match a one-shot noding/selection run, so the
  // canonical rings (including self-touching holes) are reproduced.
  std::stable_sort(merged_edges.begin(), merged_edges.end(),
                   [](const DirectedEdge& lhs, const DirectedEdge& rhs) {
                     return canonicalEdgeKey(lhs.a, lhs.b) <
                            canonicalEdgeKey(rhs.a, rhs.b);
                   });
  internal::SelectionResult selection;
  selection.edges = std::move(merged_edges);
  std::vector<std::vector<RationalPoint>> raw_rings =
      internal::stitch(selection);
  std::vector<OutputRing> merged_rings =
      internal::normalize(std::move(raw_rings));

  StitchReport report;
  report.piece_count = job.pieces.size();
  report.seam_count = job.seams.size();
  report.seams = std::move(seam_reports);
  report.result.operation = job.pieces.front().request.operation;
  report.result.subject_fill = job.pieces.front().request.subject.fill_rule;
  report.result.clip_fill = job.pieces.front().request.clip.fill_rule;
  report.result.rings = std::move(merged_rings);
  report.result.statistics.output_rings = report.result.rings.size();
  report.result.statistics.selected_edges = selection.edges.size();
  for (const Result& piece_result : results) {
    report.result.contacts.insert(report.result.contacts.end(),
                                 piece_result.contacts.begin(),
                                 piece_result.contacts.end());
  }
  report.result.digest = stableDigest(canonicalResultPayload(report.result));

  if (job.original_request.has_value()) {
    const Request& original = *job.original_request;
    const Result one_shot = engine.overlay(original);
    Rational stitched_double_area;
    Rational one_shot_double_area;
    for (const OutputRing& ring : report.result.rings) {
      stitched_double_area = stitched_double_area + ring.signed_double_area;
    }
    for (const OutputRing& ring : one_shot.rings) {
      one_shot_double_area = one_shot_double_area + ring.signed_double_area;
    }
    report.equivalence.checked = true;
    report.equivalence.stitched_double_area = stitched_double_area;
    report.equivalence.one_shot_double_area = one_shot_double_area;
    report.equivalence.area_match = stitched_double_area == one_shot_double_area;
    report.equivalence.digest_match =
        report.result.digest == one_shot.digest;
    report.equivalence.rings_match = report.equivalence.digest_match;
    report.verification = engine.verify(original, report.result, 24);
  }

  return report;
}

}  // namespace

StitchReport stitchPieces(const StitchJob& job) { return runStitch(job); }

StitchReport Engine::stitchPieces(const StitchJob& job) const {
  return cutpoly::stitchPieces(job);
}

}  // namespace cutpoly

#include "internal.hpp"

#include <cmath>
#include <set>

namespace cutpoly::internal {

VerificationReport verifyResult(const Request& request, const Result& result,
                                std::size_t root_resolution) {
  VerificationReport report;
  std::set<std::string> directed_edges;
  for (std::size_t index = 0; index < result.rings.size(); ++index) {
    const auto& ring = result.rings[index];
    if (ring.points.size() < 3) {
      report.issues.push_back(
          {"ring_too_short", "output ring has fewer than three vertices", index});
      continue;
    }
    const Rational recomputed = signedDoubleArea(ring.points);
    if (recomputed != ring.signed_double_area) {
      report.issues.push_back(
          {"area_mismatch", "stored and recomputed exact area differ", index});
    }
    if (recomputed.isZero()) {
      report.issues.push_back({"zero_area_ring", "output contains a zero-area ring", index});
    }
    if (ring.hole != (recomputed.sign() < 0)) {
      report.issues.push_back(
          {"orientation_mismatch", "ring orientation does not match hole flag", index});
    }
    if (ring.hole && !ring.parent.has_value()) {
      report.issues.push_back(
          {"orphan_hole", "hole has no containing shell", index});
    }
    if (ring.parent.has_value() &&
        (*ring.parent >= result.rings.size() || result.rings[*ring.parent].hole)) {
      report.issues.push_back(
          {"invalid_parent", "hole parent is missing or is itself a hole", index});
    }
    for (std::size_t edge = 0; edge < ring.points.size(); ++edge) {
      const auto& a = ring.points[edge];
      const auto& b = ring.points[(edge + 1) % ring.points.size()];
      if (a == b) {
        report.issues.push_back(
            {"zero_length_edge", "ring contains a zero-length edge", index});
      }
      const std::string key = pointKey(a) + ">" + pointKey(b);
      const std::string reverse = pointKey(b) + ">" + pointKey(a);
      if (directed_edges.contains(key) || directed_edges.contains(reverse)) {
        report.issues.push_back(
            {"duplicate_boundary", "boundary edge is emitted more than once", index});
      }
      directed_edges.insert(key);
    }
    report.signed_double_area = report.signed_double_area + recomputed;
  }

  report.absolute_area = report.signed_double_area.toLongDouble() / 2.0L;
  if (report.absolute_area < -1.0e-18L) {
    report.issues.push_back(
        {"negative_total_area", "shell and hole orientation yields negative total area",
         std::nullopt});
  }

  // Independent adaptive verification.  The oracle subdivides boundary
  // cells with exact rational arithmetic, explicitly skips points it cannot
  // adjudicate, and accumulates strict coverage bounds.  An undecided result
  // is reported as an issue rather than treated as a pass.
  report.adaptive = adaptiveVerify(
      request, result,
      AdaptiveLimits{/*root_resolution=*/root_resolution,
                     /*max_depth=*/18, /*cell_budget=*/250000});
  report.grid_samples = report.adaptive.visited_cells;
  report.grid_disagreements = report.adaptive.definite_disagreements;
  if (report.adaptive.verdict == AdaptiveVerdict::Refuted) {
    if (report.adaptive.definite_disagreements != 0) {
      report.issues.push_back(
          {"adaptive_reference_disagreement",
           "adaptive independent reference disagrees with output coverage at " +
               std::to_string(report.adaptive.definite_disagreements) +
               " adjudicated samples",
           std::nullopt});
    } else {
      report.issues.push_back(
          {"coverage_bounds_violation",
           "exact engine area " +
               std::to_string(report.adaptive.exact_area) +
               " lies outside independent coverage bounds [" +
               std::to_string(report.adaptive.coverage_lower) + ", " +
               std::to_string(report.adaptive.coverage_upper) + "]",
           std::nullopt});
    }
  } else if (report.adaptive.verdict == AdaptiveVerdict::Inconclusive) {
    report.issues.push_back(
        {"adaptive_verification_inconclusive",
         "adaptive reference could not adjudicate " +
             std::to_string(report.adaptive.unresolved_cells) +
             " boundary cells within resource limits; coverage bounds [" +
             std::to_string(report.adaptive.coverage_lower) + ", " +
             std::to_string(report.adaptive.coverage_upper) +
             "] do not determine the verdict",
         std::nullopt});
  }
  report.ok = report.issues.empty();
  return report;
}

}  // namespace cutpoly::internal

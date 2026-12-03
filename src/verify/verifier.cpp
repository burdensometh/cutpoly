#include "internal.hpp"

#include <cmath>
#include <set>

namespace cutpoly::internal {
namespace {

// Exact containment of a hole by a shell, used only to cross-check the
// parent relationship independently of how the production normalizer chose
// it. A hole vertex lying strictly inside the shell (and not on its
// boundary) witnesses containment.
bool shellEnclosesHole(const OutputRing& shell, const OutputRing& hole) {
  for (const auto& vertex : hole.points) {
    bool on_boundary = false;
    for (std::size_t i = 0; i < shell.points.size() && !on_boundary; ++i) {
      const auto& a = shell.points[i];
      const auto& b = shell.points[(i + 1) % shell.points.size()];
      if (cross(a, b, vertex).isZero() && pointOnSegment(vertex, a, b)) {
        on_boundary = true;
      }
    }
    if (on_boundary) continue;
    if (ringContainsPoint(shell.points, vertex)) return true;
  }
  return false;
}

}  // namespace

VerificationReport verifyResult(const Request& request, const Result& result,
                                std::size_t grid_resolution) {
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
    if (ring.hole && ring.parent.has_value() &&
        *ring.parent < result.rings.size() && !result.rings[*ring.parent].hole) {
      const auto& parent = result.rings[*ring.parent];
      if (!shellEnclosesHole(parent, ring)) {
        report.issues.push_back(
            {"parent_does_not_contain_hole",
             "hole parent does not enclose the hole", index});
      }
      const long double parent_area = std::fabs(parent.signed_double_area.toLongDouble());
      for (std::size_t other = 0; other < result.rings.size(); ++other) {
        if (other == *ring.parent || result.rings[other].hole) continue;
        const long double other_area =
            std::fabs(result.rings[other].signed_double_area.toLongDouble());
        if (other_area < parent_area && shellEnclosesHole(result.rings[other], ring)) {
          report.issues.push_back(
              {"parent_not_smallest", "a smaller enclosing shell exists", index});
          break;
        }
      }
    }
    if (ring.id.empty() || ring.id != ringIdentity(ring.points)) {
      report.issues.push_back(
          {"unstable_identifier", "ring id does not match its canonical geometry", index});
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
  report.grid_disagreements =
      gridDisagreements(request, result, grid_resolution, &report.grid_samples);
  if (report.grid_disagreements != 0) {
    report.issues.push_back(
        {"grid_reference_disagreement",
         "independent cell-center reference disagrees with output coverage at " +
             std::to_string(report.grid_disagreements) + " samples",
         std::nullopt});
  }
  report.ok = report.issues.empty();
  return report;
}

}  // namespace cutpoly::internal

#pragma once

#include "cutpoly/types.hpp"

#include <optional>
#include <string>

namespace cutpoly {

struct PointLocation {
  bool subject_inside{false};
  bool clip_inside{false};
  bool result_inside{false};
  bool on_subject_boundary{false};
  bool on_clip_boundary{false};
};

struct VerificationIssue {
  std::string code;
  std::string message;
  std::optional<std::size_t> ring;
};

enum class AdaptiveVerdict { Confirmed, Refuted, Inconclusive };

struct AdaptiveCoverage {
  AdaptiveVerdict verdict{AdaptiveVerdict::Inconclusive};
  // Strict rational bounds on the independently measured covered area.  The
  // lower bound only counts area adjudicated inside; the upper bound also
  // counts every cell the oracle could not resolve.
  long double coverage_lower{};
  long double coverage_upper{};
  // Exact engine area, kept as the final reference for the bound check.
  long double exact_area{};
  std::size_t root_cells{};
  std::size_t visited_cells{};
  std::size_t subdivisions{};
  std::size_t uniform_cells{};
  std::size_t split_cells{};
  std::size_t unresolved_cells{};
  std::size_t boundary_points_skipped{};
  std::size_t definite_disagreements{};
  bool cell_budget_exhausted{false};
  bool depth_limit_reached{false};
};

struct VerificationReport {
  bool ok{true};
  Rational signed_double_area;
  long double absolute_area{};
  // Legacy fixed-grid counters, retained for protocol compatibility.
  std::size_t grid_samples{};
  std::size_t grid_disagreements{};
  AdaptiveCoverage adaptive;
  std::vector<VerificationIssue> issues;
};

class Engine {
 public:
  [[nodiscard]] Result overlay(const Request& request) const;
  [[nodiscard]] PointLocation inspect(const Request& request, long double x,
                                      long double y) const;
  // Independently verify an overlay result.  root_resolution sets the
  // adaptive quadtree's root grid; boundary cells subdivide from there under
  // internal depth and cell-budget limits.  Returns a confirmed, refuted, or
  // explicitly inconclusive verdict (an inconclusive result is never ok).
  [[nodiscard]] VerificationReport verify(const Request& request,
                                          const Result& result,
                                          std::size_t root_resolution = 48) const;
};

[[nodiscard]] Request requestFromJson(const std::string& text);
[[nodiscard]] std::string requestToJson(const Request& request, bool pretty = true);
[[nodiscard]] std::string resultToJson(const Result& result, bool pretty = true);
[[nodiscard]] std::string verificationToJson(const VerificationReport& report,
                                             bool pretty = true);
[[nodiscard]] Request readLegacyV1(const std::string& text);
[[nodiscard]] std::string writeLegacyV1(const Request& request);
[[nodiscard]] std::string stableDigest(const std::string& bytes);

}  // namespace cutpoly

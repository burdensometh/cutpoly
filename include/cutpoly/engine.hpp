#pragma once

#include "cutpoly/types.hpp"

#include <optional>
#include <string>

namespace cutpoly {

struct PointLocation {
  bool subject_inside{false};
  bool clip_inside{false};
  bool result_inside{false};
  // True outer boundary of the layer's union coverage: one side of the edge
  // is covered, the other is not.
  bool on_subject_boundary{false};
  bool on_clip_boundary{false};
  // Internal edge: the point lies on a block edge whose both sides are
  // covered by the layer (another block covers the neighbourhood), so the
  // edge is not part of the layer's outer boundary.
  bool on_subject_internal_edge{false};
  bool on_clip_internal_edge{false};
};

struct VerificationIssue {
  std::string code;
  std::string message;
  std::optional<std::size_t> ring;
};

struct VerificationReport {
  bool ok{true};
  Rational signed_double_area;
  long double absolute_area{};
  std::size_t grid_samples{};
  std::size_t grid_disagreements{};
  std::vector<VerificationIssue> issues;
};

class Engine {
 public:
  [[nodiscard]] Result overlay(const Request& request) const;
  [[nodiscard]] PointLocation inspect(const Request& request, long double x,
                                      long double y) const;
  [[nodiscard]] VerificationReport verify(const Request& request,
                                          const Result& result,
                                          std::size_t grid_resolution = 48) const;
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

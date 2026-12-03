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
  // Query coordinates are expressed in the request's shared target frame:
  // when a projection is present this is the unprojected layer's coordinate
  // system, the same frame in which result rings and contact witnesses are
  // reported. The long-double overload is a convenience floating query.
  [[nodiscard]] PointLocation inspect(const Request& request, long double x,
                                      long double y) const;
  // Exact rational point query in the same target frame; boundary flags are
  // decided with exact predicates against the projected working layers.
  [[nodiscard]] PointLocation inspect(const Request& request,
                                      const RationalPoint& point) const;
  [[nodiscard]] VerificationReport verify(const Request& request,
                                          const Result& result,
                                          std::size_t grid_resolution = 48) const;
};

[[nodiscard]] Request requestFromJson(const std::string& text);
[[nodiscard]] std::string requestToJson(const Request& request, bool pretty = true);
[[nodiscard]] std::string resultToJson(const Result& result, bool pretty = true);
// Renders the projection descriptor carried by a request or result snapshot.
// A nullopt renders the explicit "no projection" descriptor so a reopened
// document can always state which coordinate setup produced its result.
[[nodiscard]] std::string projectionToJson(const std::optional<Projection>& projection,
                                           bool pretty = true);
[[nodiscard]] std::string verificationToJson(const VerificationReport& report,
                                             bool pretty = true);
[[nodiscard]] Request readLegacyV1(const std::string& text);
[[nodiscard]] std::string writeLegacyV1(const Request& request);
[[nodiscard]] std::string stableDigest(const std::string& bytes);

}  // namespace cutpoly

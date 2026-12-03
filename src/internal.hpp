#pragma once

#include "cutpoly/engine.hpp"

#include <map>
#include <set>
#include <unordered_map>
#include <utility>

namespace cutpoly::internal {

// A layer whose vertices already live in the shared overlay target frame.
// Integer-only requests are lifted to Rational points with denominator one;
// a projected source layer carries the exact rational affine image.
struct RationalLayer {
  std::vector<std::vector<RationalPoint>> rings;
  FillRule fill_rule{FillRule::EvenOdd};
};

struct WorkingRequest {
  Operation operation{Operation::Intersection};
  RationalLayer subject;
  RationalLayer clip;
  // The resolved projection, copied from the request; nullopt means the raw
  // integer coordinates are used unchanged.
  std::optional<Projection> projection;
};

// Validates the raw integer request and builds the exact target-frame working
// model. A zero projection scale is rejected here (and at JSON parse time).
[[nodiscard]] WorkingRequest buildWorkingRequest(const Request& request);

struct SourceSegment {
  RationalPoint a;
  RationalPoint b;
  std::size_t layer{};
  std::size_t ring{};
  std::size_t edge{};
  std::size_t id{};
};

struct AtomicEdge {
  RationalPoint a;
  RationalPoint b;
  std::set<std::size_t> source_segments;
  unsigned layer_mask{};
};

struct NodingResult {
  std::vector<SourceSegment> sources;
  std::vector<AtomicEdge> edges;
  std::vector<Contact> contacts;
  std::size_t candidate_pairs{};
  std::size_t exact_intersections{};
};

struct DirectedEdge {
  RationalPoint a;
  RationalPoint b;
  std::size_t atomic_edge{};
};

struct SelectionResult {
  std::vector<DirectedEdge> edges;
};

[[nodiscard]] int orientation(const IntPoint& a, const IntPoint& b,
                              const IntPoint& c);
[[nodiscard]] bool pointOnSegment(const IntPoint& point, const IntPoint& a,
                                  const IntPoint& b);
[[nodiscard]] bool pointOnSegment(const RationalPoint& point,
                                  const RationalPoint& a,
                                  const RationalPoint& b);
[[nodiscard]] long double ringArea(const IntRing& ring);
[[nodiscard]] bool pointInLayer(const Layer& layer, long double x, long double y,
                                bool* boundary = nullptr);
[[nodiscard]] bool pointInLayerExact(const Layer& layer,
                                     const RationalPoint& point,
                                     bool* boundary = nullptr);
[[nodiscard]] bool pointInRationalLayerExact(const RationalLayer& layer,
                                             const RationalPoint& point,
                                             bool* boundary = nullptr);
[[nodiscard]] bool pointInRationalLayerFloating(const RationalLayer& layer,
                                                long double x, long double y,
                                                bool* boundary = nullptr);
[[nodiscard]] bool pointInResult(const std::vector<OutputRing>& rings,
                                 long double x, long double y,
                                 bool* boundary = nullptr);
[[nodiscard]] bool booleanValue(Operation operation, bool subject, bool clip);
[[nodiscard]] NodingResult node(const WorkingRequest& request);
[[nodiscard]] SelectionResult selectBoundary(const WorkingRequest& request,
                                             const NodingResult& noding);
[[nodiscard]] std::vector<std::vector<RationalPoint>> stitch(
    const SelectionResult& selection);
[[nodiscard]] std::vector<OutputRing> normalize(
    std::vector<std::vector<RationalPoint>> rings);
[[nodiscard]] VerificationReport verifyResult(const WorkingRequest& request,
                                               const Result& result,
                                               std::size_t grid_resolution);
[[nodiscard]] std::size_t gridDisagreements(const WorkingRequest& request,
                                            const Result& result,
                                            std::size_t resolution,
                                            std::size_t* samples);

}  // namespace cutpoly::internal

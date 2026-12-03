#pragma once

#include "cutpoly/engine.hpp"

#include <map>
#include <set>
#include <unordered_map>
#include <utility>

namespace cutpoly::internal {

struct SourceSegment {
  IntPoint a;
  IntPoint b;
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
[[nodiscard]] bool pointInResultExact(const std::vector<OutputRing>& rings,
                                      const RationalPoint& point,
                                      bool* boundary = nullptr);

// Exact horizontal sweep classifier.  A slice at each distinct probe y is
// built once and shared, turning membership from an O(edges) winding scan
// into an O(log crossings) binary search.  Independent of the engine's edge
// selector: it recomputes membership from raw ring geometry.
class PointSweep {
 public:
  virtual ~PointSweep() = default;
  [[nodiscard]] virtual bool contains(const RationalPoint& point,
                                      bool* on_boundary = nullptr) = 0;
};
[[nodiscard]] PointSweep* makeLayerSweep(const Layer& layer);
[[nodiscard]] PointSweep* makeResultSweep(
    const std::vector<OutputRing>& rings);
[[nodiscard]] bool pointInResult(const std::vector<OutputRing>& rings,
                                 long double x, long double y,
                                 bool* boundary = nullptr);
[[nodiscard]] bool booleanValue(Operation operation, bool subject, bool clip);
[[nodiscard]] NodingResult node(const Request& request);
[[nodiscard]] SelectionResult selectBoundary(const Request& request,
                                             const NodingResult& noding);
[[nodiscard]] std::vector<std::vector<RationalPoint>> stitch(
    const SelectionResult& selection);
[[nodiscard]] std::vector<OutputRing> normalize(
    std::vector<std::vector<RationalPoint>> rings);
[[nodiscard]] VerificationReport verifyResult(const Request& request,
                                               const Result& result,
                                               std::size_t root_resolution);
struct AdaptiveLimits {
  std::size_t root_resolution{48};
  std::size_t max_depth{18};
  std::size_t cell_budget{250000};
};
[[nodiscard]] AdaptiveCoverage adaptiveVerify(
    const Request& request, const Result& result,
    const AdaptiveLimits& limits = AdaptiveLimits{});

}  // namespace cutpoly::internal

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
  std::size_t block{};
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

// How an exact point relates to the edges of a layer's union coverage.
struct LayerEdgeClassification {
  bool on_edge{false};
  bool true_boundary{false};
  bool internal_edge{false};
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
[[nodiscard]] bool pointInResult(const std::vector<OutputRing>& rings,
                                 long double x, long double y,
                                 bool* boundary = nullptr);
[[nodiscard]] LayerEdgeClassification classifyLayerEdgePoint(
    const Layer& layer, const RationalPoint& point);
[[nodiscard]] std::string fillSummary(const std::vector<FillRule>& fills);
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
                                               std::size_t grid_resolution);
[[nodiscard]] std::size_t gridDisagreements(const Request& request,
                                            const Result& result,
                                            std::size_t resolution,
                                            std::size_t* samples);

}  // namespace cutpoly::internal

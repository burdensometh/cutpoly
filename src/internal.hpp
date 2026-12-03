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

struct TContactObservation {
  RationalPoint point;
  std::size_t hit_source{};
  std::size_t terminating_source{};
  std::string dedup_key;
};

struct NodingResult {
  std::vector<SourceSegment> sources;
  std::vector<AtomicEdge> edges;
  std::vector<Contact> contacts;
  // Raw role-resolved T observations captured while pairing source segments.
  // hit_source is the edge containing the point in its interior;
  // terminating_source is the edge ending at the point.
  std::vector<TContactObservation> t_observations;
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
[[nodiscard]] bool pointInResult(const std::vector<OutputRing>& rings,
                                 long double x, long double y,
                                 bool* boundary = nullptr);
[[nodiscard]] bool booleanValue(Operation operation, bool subject, bool clip);
[[nodiscard]] NodingResult node(const Request& request);
[[nodiscard]] SelectionResult selectBoundary(const Request& request,
                                             const NodingResult& noding);
[[nodiscard]] std::vector<TContactWitness> buildTContactWitnesses(
    const NodingResult& noding, const SelectionResult& selection,
    const std::vector<OutputRing>& rings);
// Exact point-on-normalized-ring lookup; the point may be a removed collinear
// vertex and therefore need not equal any ring.points entry.
[[nodiscard]] bool locateOnResultRings(const std::vector<OutputRing>& rings,
                                      const RationalPoint& point,
                                      ResultEdgeRef* reference = nullptr);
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

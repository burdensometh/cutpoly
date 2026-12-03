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
                                               std::size_t grid_resolution);
[[nodiscard]] std::size_t gridDisagreements(const Request& request,
                                            const Result& result,
                                            std::size_t resolution,
                                            std::size_t* samples);

// Phase-snapshot materialization and reconstruction. The snapshot stores exact
// rational nodes plus source provenance; rebuilding these internal structures
// never re-runs the noder, so a resumed run cannot acquire a different atomic
// edge set than the interrupted run.
[[nodiscard]] StageSnapshot buildNodedSnapshot(
    const Request& request, const NodingResult& noding, const Statistics& stats,
    const std::vector<std::string>& receipts);
[[nodiscard]] StageSnapshot buildSelectedSnapshot(
    StageSnapshot noded_snapshot, const SelectionResult& selection,
    const Statistics& stats, const std::vector<std::string>& receipts);
[[nodiscard]] NodingResult rebuildNoding(const StageSnapshot& snapshot);
[[nodiscard]] SelectionResult rebuildSelection(
    const StageSnapshot& snapshot, const NodingResult& noding);

}  // namespace cutpoly::internal

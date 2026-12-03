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

// A complete, self-verifying phase receipt. Every field is materialized to disk
// so a resumed run never recomputes the atomic-edge set (which could silently
// diverge from the interrupted run). Recovery is refused unless the receipt is
// structurally complete, its checksum matches, and its request summary matches.
struct StageSnapshot {
  std::string phase;  // "noded" or "selected"
  std::string request_json;
  std::string request_digest;

  // Parsed request, rebuilt from request_json and re-validated against the
  // digest and the two layer fill rules carried explicitly below.
  Request request;

  // Noded-phase materialization: exact nodes, original source edges and the
  // provenance of every atomic edge.
  std::vector<RationalPoint> nodes;
  struct SnapshotSource {
    std::int64_t ax{};
    std::int64_t ay{};
    std::int64_t bx{};
    std::int64_t by{};
    std::size_t layer{};
    std::size_t ring{};
    std::size_t edge{};
    std::size_t id{};
  };
  std::vector<SnapshotSource> sources;
  struct SnapshotAtomicEdge {
    std::size_t a{};  // index into nodes
    std::size_t b{};
    std::vector<std::size_t> source_segments;
    unsigned layer_mask{};
  };
  std::vector<SnapshotAtomicEdge> atomic_edges;
  struct SnapshotContact {
    ContactKind kind{ContactKind::EndpointTouch};
    std::size_t point{};
    std::optional<std::size_t> overlap_end;
    std::size_t first_segment{};
    std::size_t second_segment{};
  };
  std::vector<SnapshotContact> contacts;
  std::size_t candidate_pairs{};
  std::size_t exact_intersections{};

  // Selected-phase materialization: directed references into atomic_edges.
  struct SnapshotDirectedEdge {
    std::size_t atomic_edge{};
    bool reversed{false};  // true when the boundary runs b -> a
  };
  std::vector<SnapshotDirectedEdge> selected_edges;

  // Base Result fields accumulated through the materialized phase.
  Operation operation{Operation::Intersection};
  FillRule subject_fill{FillRule::EvenOdd};
  FillRule clip_fill{FillRule::EvenOdd};
  std::vector<std::string> receipts;
  Statistics statistics;
};

class Engine {
 public:
  // One-shot overlay; identical behavior to the baseline when no
  // CUTPOLY_FAIL_AFTER checkpoint path is configured.
  [[nodiscard]] Result overlay(const Request& request) const;
  // Overlay that materializes a complete phase receipt at the
  // CUTPOLY_FAIL_AFTER interruption point, then throws the controlled
  // interruption. On a normal (non-interrupted) run no file is written.
  [[nodiscard]] Result overlayWithCheckpoint(const Request& request,
                                             const std::string& checkpoint_path) const;
  // Resume from a complete receipt. The recovered result is byte-identical to
  // a one-shot run of the same request. Throws std::invalid_argument when the
  // receipt is incomplete, corrupt, or its request summary does not match.
  // When expected_request is provided it must match the receipt request
  // exactly; reusing a receipt with a different request is rejected.
  [[nodiscard]] Result resumeOverlay(const StageSnapshot& snapshot,
                                     std::optional<Request> expected_request =
                                         std::nullopt) const;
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

// Deterministic, line-oriented phase-receipt serialization. The final line is
// an FNV1a-64 checksum over every preceding byte, so truncation or mutation of
// any record (including the embedded request summary) is detected on load.
[[nodiscard]] std::string encodeStageSnapshot(const StageSnapshot& snapshot);
[[nodiscard]] StageSnapshot decodeStageSnapshot(const std::string& text);
void saveStageSnapshot(const std::string& path, const StageSnapshot& snapshot);
[[nodiscard]] StageSnapshot loadStageSnapshot(const std::string& path);

}  // namespace cutpoly

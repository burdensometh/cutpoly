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

// ---------------------------------------------------------------------------
// Piece stitching (split-map reassembly)
//
// A map editor may split one wide extent into two or more adjacent
// rectangular cut pieces, run the overlay kernel independently on every
// piece, and then stitch the piece results back into the complete map.
//
// Every cut seam carries a stable identity coming from the manual cutting
// step (SeamSpec::id). The stitcher matches seam boundaries by geometric
// interval rather than by exact edge equality, so one side splitting a seam
// into several segments is handled without leaving short residual edges.
// A seam interval that carries result area on BOTH sides cancels (it is an
// internal edge of the reassembled map); an interval that carries area on
// only one side is kept as a real boundary. Rings (including holes) that
// cross a seam are rejoined and re-parented globally.
// ---------------------------------------------------------------------------

struct IntRect {
  IntPoint min;  // lower corner (minimum x, minimum y)
  IntPoint max;  // upper corner (maximum x, maximum y)
};

struct SeamSpec {
  /// Stable identity of this manual cut seam; unique within a stitch job.
  std::string id;
  /// Piece ids joined by this seam (must reference existing PieceSpec::id).
  std::string piece_a;
  std::string piece_b;
  /// Seam segment endpoints in the shared global coordinate frame. The seam
  /// must be axis aligned and must equal the shared edge of the two domains.
  IntPoint a;
  IntPoint b;
};

struct PieceSpec {
  /// Unique non-empty piece identity.
  std::string id;
  /// Rectangular coordinate domain of this cut piece in the shared frame.
  IntRect domain;
  /// Request (operation and fill rules) used to produce the piece result.
  Request request;
  /// Overlay result for this piece. If absent, Engine::overlay(request) is
  /// run while stitching.
  std::optional<Result> result;
};

struct StitchOptions {
  /// Reject when a piece result contains points outside its declared domain.
  bool validate_domain_bounds{true};
  /// Re-run each piece request and reject when the supplied result digest
  /// does not match the freshly computed one.
  bool verify_piece_digests{false};
};

enum class SeamIntervalAction {
  /// Both adjacent pieces contribute a boundary on this interval: the seam
  /// is internal and cancels.
  Canceled,
  /// Only piece_a contributes: its directed boundary is retained.
  KeepA,
  /// Only piece_b contributes: its directed boundary is retained.
  KeepB,
  /// Neither side reaches the seam on this interval.
  Absent
};

struct SeamIntervalReport {
  RationalPoint lo;
  RationalPoint hi;
  SeamIntervalAction action{SeamIntervalAction::Absent};
  bool coverage_a{false};
  bool coverage_b{false};
};

struct SeamReport {
  std::string id;
  std::string piece_a;
  std::string piece_b;
  std::vector<SeamIntervalReport> intervals;
  std::size_t canceled_intervals{};
  std::size_t retained_intervals{};
};

struct StitchEquivalence {
  bool checked{false};
  bool area_match{false};
  bool digest_match{false};
  bool rings_match{false};
  Rational stitched_double_area;
  Rational one_shot_double_area;
};

struct StitchJob {
  std::vector<PieceSpec> pieces;
  std::vector<SeamSpec> seams;
  StitchOptions options;
  /// Optional request for the original unsplit extent. When present the
  /// stitcher runs the one-shot overlay and compares area and canonical
  /// rings against the reassembled result.
  std::optional<Request> original_request;
};

struct StitchReport {
  /// Reassembled, canonicalized result (same schema as Engine::overlay).
  Result result;
  std::vector<SeamReport> seams;
  std::size_t piece_count{};
  std::size_t seam_count{};
  StitchEquivalence equivalence;
  /// Independent verification against original_request, when provided.
  std::optional<VerificationReport> verification;
  std::vector<std::string> warnings;
};

/// Cut one request along an axis-aligned line through the request bounding
/// box into two adjacent rectangular piece requests. Cut points must stay on
/// signed-integer coordinates (axis-aligned map data); otherwise
/// std::invalid_argument is thrown.
struct SplitPieces {
  Request original;
  Request left;
  Request right;
  IntRect left_domain;
  IntRect right_domain;
  SeamSpec seam;
};

class Engine {
 public:
  [[nodiscard]] Result overlay(const Request& request) const;
  [[nodiscard]] PointLocation inspect(const Request& request, long double x,
                                      long double y) const;
  [[nodiscard]] VerificationReport verify(const Request& request,
                                          const Result& result,
                                          std::size_t grid_resolution = 48) const;
  /// Validate and reassemble a split-map stitch job.
  /// Throws std::invalid_argument when domains, seam identities or requests
  /// are inconsistent.
  [[nodiscard]] StitchReport stitchPieces(const StitchJob& job) const;
};

[[nodiscard]] Request requestFromJson(const std::string& text);
[[nodiscard]] std::string requestToJson(const Request& request, bool pretty = true);
[[nodiscard]] std::string resultToJson(const Result& result, bool pretty = true);
[[nodiscard]] std::string verificationToJson(const VerificationReport& report,
                                             bool pretty = true);
[[nodiscard]] Request readLegacyV1(const std::string& text);
[[nodiscard]] std::string writeLegacyV1(const Request& request);
[[nodiscard]] std::string stableDigest(const std::string& bytes);

/// Validate a stitch job and merge the piece results into one canonical Result.
/// Throws std::invalid_argument on any inconsistent coordinate domain, seam
/// identity or request metadata.
[[nodiscard]] StitchReport stitchPieces(const StitchJob& job);

/// Split a request's geometry and bounding domain along x=cut (axis=='x',
/// a vertical seam) or y=cut (axis=='y', a horizontal seam).
[[nodiscard]] SplitPieces splitRequestAxis(const Request& request, char axis,
                                           std::int64_t cut);

/// Build a ready-to-run StitchJob (pieces carry requests but no results;
/// the stitcher computes each piece overlay) from a split.
[[nodiscard]] StitchJob stitchJobFromSplit(const SplitPieces& split,
                                          const std::string& seam_id =
                                              "manual-seam");

/// JSON protocol for piece stitching. The job JSON accepts pieces with
/// optional embedded result snapshots and an optional original_request.
[[nodiscard]] StitchJob stitchJobFromJson(const std::string& text);
[[nodiscard]] std::string stitchJobToJson(const StitchJob& job,
                                          bool pretty = true);
[[nodiscard]] std::string stitchReportToJson(const StitchReport& report,
                                             bool pretty = true);

/// Parse a result snapshot previously emitted by resultToJson (exact
/// rational coordinates are preserved).
[[nodiscard]] Result resultFromJson(const std::string& text);

/// Stable canonical payload used for result digests (shared by the overlay
/// engine and the stitcher so stitched and one-shot digests are comparable).
[[nodiscard]] std::string canonicalResultPayload(const Result& result);

}  // namespace cutpoly

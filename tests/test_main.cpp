#include "cutpoly/engine.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
  if (!condition) {
    ++failures;
    std::cerr << "FAIL: " << message << "\n";
  }
}

cutpoly::Layer layer(std::initializer_list<cutpoly::IntRing> rings,
                     cutpoly::FillRule fill = cutpoly::FillRule::EvenOdd) {
  return {std::vector<cutpoly::IntRing>(rings), fill};
}

long double area(const cutpoly::Result& result) {
  cutpoly::Rational twice;
  for (const auto& ring : result.rings) twice = twice + ring.signed_double_area;
  return twice.toLongDouble() / 2.0L;
}

void rectangles() {
  cutpoly::Engine engine;
  cutpoly::Request request{layer({{{0, 0}, {6, 0}, {6, 5}, {0, 5}}}),
                           layer({{{3, -1}, {8, -1}, {8, 3}, {3, 3}}}),
                           cutpoly::Operation::Intersection};
  auto result = engine.overlay(request);
  check(result.rings.size() == 1, "rectangle intersection has one ring");
  check(std::fabs(area(result) - 9.0L) < 1e-12L, "rectangle intersection area is 9");
  check(result.statistics.atomic_edges == 12, "crossings split rectangle edges");
  check(engine.verify(request, result, 24).ok, "rectangle intersection verifies");

  request.operation = cutpoly::Operation::Union;
  result = engine.overlay(request);
  check(std::fabs(area(result) - 41.0L) < 1e-12L, "rectangle union area is 41");
  check(engine.verify(request, result, 24).ok, "rectangle union verifies");

  request.operation = cutpoly::Operation::Difference;
  result = engine.overlay(request);
  check(std::fabs(area(result) - 21.0L) < 1e-12L, "rectangle difference area is 21");

  request.operation = cutpoly::Operation::Xor;
  result = engine.overlay(request);
  check(std::fabs(area(result) - 32.0L) < 1e-12L, "rectangle xor area is 32");
}

void rationalCrossing() {
  cutpoly::Engine engine;
  cutpoly::Request request{
      layer({{{0, 0}, {5, 0}, {0, 5}}}),
      layer({{{1, -1}, {4, 5}, {6, -1}}}),
      cutpoly::Operation::Intersection};
  const auto result = engine.overlay(request);
  bool found_fraction = false;
  for (const auto& ring : result.rings) {
    for (const auto& point : ring.points) {
      if (!point.x.isInteger() || !point.y.isInteger()) found_fraction = true;
    }
  }
  check(found_fraction, "non-integral crossing remains exact rational");
  check(engine.verify(request, result, 40).ok, "rational crossing verifies");
}

void holeAndTouch() {
  cutpoly::Engine engine;
  cutpoly::Request request{
      layer({{{0, 0}, {12, 0}, {12, 12}, {0, 12}}}, cutpoly::FillRule::NonZero),
      layer({{{3, 3}, {9, 3}, {9, 9}, {3, 9}}}),
      cutpoly::Operation::Difference};
  auto result = engine.overlay(request);
  check(result.rings.size() == 2, "difference creates shell and hole");
  check(!result.rings[0].hole && result.rings[1].hole, "hole orientation is canonical");
  check(result.rings[1].parent == std::optional<std::size_t>(0), "hole parent is shell");
  check(std::fabs(area(result) - 108.0L) < 1e-12L, "hole area is subtracted");

  request = {layer({{{0, 0}, {2, 0}, {2, 2}, {0, 2}}}),
             layer({{{2, 0}, {4, 0}, {4, 2}, {2, 2}}}),
             cutpoly::Operation::Intersection};
  result = engine.overlay(request);
  check(result.rings.empty(), "shared edge has no intersection area");
  bool overlap = false;
  for (const auto& contact : result.contacts) {
    if (contact.kind == cutpoly::ContactKind::CollinearOverlap) overlap = true;
  }
  check(overlap, "shared edge is reported as collinear overlap contact");
}

void selfIntersectionAndFill() {
  cutpoly::Engine engine;
  cutpoly::Request request{
      layer({{{0, 0}, {6, 6}, {0, 6}, {6, 0}}}), layer({}),
      cutpoly::Operation::Union};
  const auto result = engine.overlay(request);
  check(result.rings.size() == 2, "even-odd bowtie becomes two components");
  check(std::fabs(area(result) - 18.0L) < 1e-12L, "bowtie area is 18");
  check(engine.verify(request, result, 32).ok, "self-intersection output verifies");
}

void canonicalAndProtocol() {
  cutpoly::Engine engine;
  cutpoly::Request first{layer({{{0, 0}, {5, 0}, {5, 4}, {0, 4}}}), layer({}),
                         cutpoly::Operation::Union};
  cutpoly::Request rotated{layer({{{5, 4}, {5, 0}, {0, 0}, {0, 4}}}), layer({}),
                           cutpoly::Operation::Union};
  const auto a = engine.overlay(first);
  const auto b = engine.overlay(rotated);
  check(a.digest == b.digest, "rotated and reversed equivalent input has stable digest");

  const std::string json = cutpoly::requestToJson(first, false);
  const auto parsed = cutpoly::requestFromJson(json);
  check(engine.overlay(parsed).digest == a.digest, "JSON request roundtrip preserves result");

  const std::string v1 = cutpoly::writeLegacyV1(first);
  const auto migrated = cutpoly::readLegacyV1(v1);
  check(engine.overlay(migrated).digest == a.digest, "v1 writer and reader preserve integers");
}

void largeIntegers() {
  constexpr std::int64_t base = 9007199254740993LL;
  cutpoly::Engine engine;
  cutpoly::Request request{
      layer({{{base, 0}, {base + 10, 0}, {base + 10, 10}, {base, 10}}}),
      layer({{{base + 5, -5}, {base + 15, -5}, {base + 15, 5}, {base + 5, 5}}}),
      cutpoly::Operation::Intersection};
  const auto result = engine.overlay(request);
  check(std::fabs(area(result) - 25.0L) < 1e-12L,
        "coordinates above double exact range retain topology");
}

void invalidInput() {
  bool rejected = false;
  try {
    cutpoly::Engine engine;
    (void)engine.overlay({layer({{{0, 0}, {1, 1}}}), layer({}),
                          cutpoly::Operation::Union});
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, "ring with fewer than three vertices is rejected");

  rejected = false;
  try {
    (void)cutpoly::requestFromJson(
        R"({"operation":"union","subject":{"fill_rule":"even_odd","rings":[[[0.5,0],[1,0],[0,1]]]},"clip":{"fill_rule":"even_odd","rings":[]}})");
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, "fractional JSON input coordinate is rejected");
}

// ---------------------------------------------------------------------------
// Piece stitching (split-map reassembly)
// ---------------------------------------------------------------------------

cutpoly::Rational totalDoubleArea(const cutpoly::Result& result) {
  cutpoly::Rational total;
  for (const auto& ring : result.rings) total = total + ring.signed_double_area;
  return total;
}

/// Exact unordered set of normalized boundary edges (endpoint keys), so that
/// "same boundaries" is checked independently of how a point-contact junction
/// is packaged into rings by the deterministic stitcher.
std::set<std::string> boundaryEdgeSet(const cutpoly::Result& result) {
  std::set<std::string> edges;
  for (const auto& ring : result.rings) {
    for (std::size_t i = 0; i < ring.points.size(); ++i) {
      const auto& a = ring.points[i];
      const auto& b = ring.points[(i + 1) % ring.points.size()];
      const std::string ka = cutpoly::pointKey(a);
      const std::string kb = cutpoly::pointKey(b);
      edges.insert(ka < kb ? ka + "|" + kb : kb + "|" + ka);
    }
  }
  return edges;
}

cutpoly::IntRect rect(std::int64_t x0, std::int64_t y0, std::int64_t x1,
                      std::int64_t y1) {
  return {{x0, y0}, {x1, y1}};
}

cutpoly::PieceSpec stitchedPiece(const std::string& id,
                                const cutpoly::IntRect& domain,
                                const cutpoly::Request& request,
                                cutpoly::Engine& engine) {
  cutpoly::PieceSpec piece;
  piece.id = id;
  piece.domain = domain;
  piece.request = request;
  piece.result = engine.overlay(request);
  return piece;
}

cutpoly::StitchJob twoPieceJob(cutpoly::PieceSpec left, cutpoly::PieceSpec right,
                               cutpoly::IntPoint seam_a, cutpoly::IntPoint seam_b,
                               const std::string& seam_id = "manual-seam",
                               std::optional<cutpoly::Request> original = {}) {
  cutpoly::StitchJob job;
  job.pieces.push_back(std::move(left));
  job.pieces.push_back(std::move(right));
  job.seams.push_back({seam_id, "left", "right", seam_a, seam_b});
  job.original_request = std::move(original);
  return job;
}

void expectStitchRejection(cutpoly::StitchJob& job, const std::string& label) {
  bool rejected = false;
  try {
    (void)cutpoly::stitchPieces(job);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, ("stitch rejects inconsistent job: " + label).c_str());
}

/// Insert a collinear vertex into the first ring edge containing p, simulating
/// one cut side splitting the seam into two segments.
void insertCollinearSeamVertex(cutpoly::OutputRing& ring,
                                const cutpoly::RationalPoint& point) {
  for (std::size_t i = 0; i < ring.points.size(); ++i) {
    const auto& a = ring.points[i];
    const auto& b = ring.points[(i + 1) % ring.points.size()];
    if (!cutpoly::cross(a, b, point).isZero() || point == a || point == b) {
      continue;
    }
    const auto between = [](const cutpoly::Rational& value,
                             const cutpoly::Rational& lo,
                             const cutpoly::Rational& hi) {
      return (value <=> lo) >= 0 && (value <=> hi) <= 0;
    };
    const cutpoly::Rational min_x = a.x < b.x ? a.x : b.x;
    const cutpoly::Rational max_x = a.x < b.x ? b.x : a.x;
    const cutpoly::Rational min_y = a.y < b.y ? a.y : b.y;
    const cutpoly::Rational max_y = a.y < b.y ? b.y : a.y;
    if (between(point.x, min_x, max_x) && between(point.y, min_y, max_y)) {
      ring.points.insert(ring.points.begin() + static_cast<std::ptrdiff_t>(i + 1),
                         point);
      return;
    }
  }
  throw std::runtime_error("insertCollinearSeamVertex: no containing edge");
}

void stitchingCanonicalCases() {
  cutpoly::Engine engine;

  // 1) Wide union region split at x=5: both sides carry area on the seam,
  //    so the shared seam cancels and the full rectangle is rebuilt.
  {
    cutpoly::Request original{
        layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}), layer({}),
        cutpoly::Operation::Union};
    cutpoly::Request left_request{
        layer({{{0, 0}, {5, 0}, {5, 10}, {0, 10}}}), layer({}),
        cutpoly::Operation::Union};
    cutpoly::Request right_request{
        layer({{{5, 0}, {10, 0}, {10, 10}, {5, 10}}}), layer({}),
        cutpoly::Operation::Union};
    auto job = twoPieceJob(
        stitchedPiece("left", rect(0, 0, 5, 10), left_request, engine),
        stitchedPiece("right", rect(5, 0, 10, 10), right_request, engine),
        {5, 0}, {5, 10}, "manual-seam", original);
    const auto report = cutpoly::stitchPieces(job);
    const auto one_shot = engine.overlay(original);
    check(report.equivalence.checked && report.equivalence.area_match,
          "union split: stitched area equals one-shot area");
    check(report.equivalence.digest_match,
          "union split: canonical stitched rings match one-shot digest");
    check(report.result.rings.size() == 1, "union split: one rebuilt ring");
    check(report.result.rings[0].points.size() == 4,
          "union split: seam vertices are collapsed to four corners");
    check(report.seams.size() == 1 &&
              report.seams[0].canceled_intervals == 1 &&
              report.seams[0].retained_intervals == 0,
          "union split: the full seam interval is canceled on both sides");
    check(engine.verify(original, report.result, 24).ok,
          "union split: stitched result verifies against original request");
  }

  // 2) Intersection where the clip ends exactly on the seam: only the left
  //    side reaches the seam, so the seam stays as a real boundary and the
  //    stitched result is identical to the one-shot result.
  {
    cutpoly::Request original{
        layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
        layer({{{0, 0}, {5, 0}, {5, 10}, {0, 10}}}),
        cutpoly::Operation::Intersection};
    cutpoly::Request left_request{
        layer({{{0, 0}, {5, 0}, {5, 10}, {0, 10}}}),
        layer({{{0, 0}, {5, 0}, {5, 10}, {0, 10}}}),
        cutpoly::Operation::Intersection};
    cutpoly::Request right_request{
        layer({{{5, 0}, {10, 0}, {10, 10}, {5, 10}}}), layer({}),
        cutpoly::Operation::Intersection};
    auto job = twoPieceJob(
        stitchedPiece("left", rect(0, 0, 5, 10), left_request, engine),
        stitchedPiece("right", rect(5, 0, 10, 10), right_request, engine),
        {5, 0}, {5, 10}, "manual-seam", original);
    const auto report = cutpoly::stitchPieces(job);
    check(report.equivalence.digest_match,
          "one-side seam: retained boundary matches one-shot digest");
    check(report.seams[0].retained_intervals == 1 &&
              report.seams[0].intervals[0].action ==
                  cutpoly::SeamIntervalAction::KeepA,
          "one-side seam: interval is retained from the area-bearing side");
    bool has_seam_edge = false;
    for (const auto& ring : report.result.rings) {
      for (std::size_t i = 0; i < ring.points.size(); ++i) {
        const auto& a = ring.points[i];
        const auto& b = ring.points[(i + 1) % ring.points.size()];
        if (a.x == cutpoly::Rational(5) && b.x == cutpoly::Rational(5) &&
            a.y == cutpoly::Rational(0) && b.y == cutpoly::Rational(10)) {
          has_seam_edge = true;
        }
      }
    }
    check(has_seam_edge, "one-side seam: real seam boundary survives");
    check(report.result.rings.size() == 1 &&
              report.result.rings[0].points.size() == 4,
          "one-side seam: canonical rectangle has no extra vertices");
  }

  // 3) A hole crossing the seam is rejoined into one hole with correct parent.
  {
    cutpoly::Request original{
        layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
        layer({{{4, 2}, {6, 2}, {6, 8}, {4, 8}}}),
        cutpoly::Operation::Difference};
    cutpoly::Request left_request{
        layer({{{0, 0}, {5, 0}, {5, 10}, {0, 10}}}),
        layer({{{4, 2}, {5, 2}, {5, 8}, {4, 8}}}),
        cutpoly::Operation::Difference};
    cutpoly::Request right_request{
        layer({{{5, 0}, {10, 0}, {10, 10}, {5, 10}}}),
        layer({{{5, 2}, {6, 2}, {6, 8}, {5, 8}}}),
        cutpoly::Operation::Difference};
    auto job = twoPieceJob(
        stitchedPiece("left", rect(0, 0, 5, 10), left_request, engine),
        stitchedPiece("right", rect(5, 0, 10, 10), right_request, engine),
        {5, 0}, {5, 10}, "crossing-hole-seam", original);
    const auto report = cutpoly::stitchPieces(job);
    check(report.equivalence.digest_match,
          "crossing hole: stitched rings match one-shot digest");
    check(report.result.rings.size() == 2,
          "crossing hole: shell and hole are both rebuilt");
    check(!report.result.rings[0].hole && report.result.rings[1].hole,
          "crossing hole: shell/hole orientation canonical after stitch");
    check(report.result.rings[1].parent == std::optional<std::size_t>(0),
          "crossing hole: hole parent is the reassembled shell");
    check(std::fabs(area(report.result) - 88.0L) < 1e-12L,
          "crossing hole: total area is 88");
    check(report.verification.has_value() && report.verification->ok,
          "crossing hole: independent verification passes");
    // The two intervals adjacent to the hole are absent (the hole opens onto
    // the cut in each piece); the outer seam intervals cancel.
    check(report.seams[0].canceled_intervals == 2 &&
              report.seams[0].retained_intervals == 0,
          "crossing hole: outer seam intervals cancel, hole span has no edge");
  }

  // 4) Mixed decisions on one seam: keep part, gap, cancel part (L-shaped
  //    clip: lower-left block ends at the seam, top band crosses it).
  {
    cutpoly::Request original{
        layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
        layer({{{0, 0}, {5, 0}, {5, 4}, {0, 4}},
              {{0, 6}, {10, 6}, {10, 10}, {0, 10}}}),
        cutpoly::Operation::Intersection};
    cutpoly::Request left_request{
        layer({{{0, 0}, {5, 0}, {5, 10}, {0, 10}}}),
        layer({{{0, 0}, {5, 0}, {5, 4}, {0, 4}},
              {{0, 6}, {5, 6}, {5, 10}, {0, 10}}}),
        cutpoly::Operation::Intersection};
    cutpoly::Request right_request{
        layer({{{5, 0}, {10, 0}, {10, 10}, {5, 10}}}),
        layer({{{5, 6}, {10, 6}, {10, 10}, {5, 10}}}),
        cutpoly::Operation::Intersection};
    auto job = twoPieceJob(
        stitchedPiece("left", rect(0, 0, 5, 10), left_request, engine),
        stitchedPiece("right", rect(5, 0, 10, 10), right_request, engine),
        {5, 0}, {5, 10}, "mixed-seam", original);
    const auto report = cutpoly::stitchPieces(job);
    check(report.equivalence.digest_match,
          "mixed seam: stitched result matches one-shot digest");
    check(report.result.rings.size() == 2,
          "mixed seam: two disconnected components rebuilt");
    const auto& intervals = report.seams[0].intervals;
    check(intervals.size() == 3 &&
              intervals[0].action == cutpoly::SeamIntervalAction::KeepA &&
              intervals[1].action == cutpoly::SeamIntervalAction::Absent &&
              intervals[2].action == cutpoly::SeamIntervalAction::Canceled,
          "mixed seam: keep / absent / cancel interval decisions");
  }

  // 5) Asymmetric segmentation: one side splits the seam at extra collinear
  //    vertices (including a very short fragment); no short edge may survive
  //    and the canonical result must equal the one-shot.
  {
    cutpoly::Request original{
        layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}), layer({}),
        cutpoly::Operation::Union};
    cutpoly::Request left_request{
        layer({{{0, 0}, {5, 0}, {5, 10}, {0, 10}}}), layer({}),
        cutpoly::Operation::Union};
    cutpoly::Request right_request{
        layer({{{5, 0}, {10, 0}, {10, 10}, {5, 10}}}), layer({}),
        cutpoly::Operation::Union};
    auto left = stitchedPiece("left", rect(0, 0, 5, 10), left_request, engine);
    auto right = stitchedPiece("right", rect(5, 0, 10, 10), right_request, engine);
    // Left side splits its seam into (5,0)-(5,1) and (5,1)-(5,10): a short
    // one-unit fragment plus the rest.
    insertCollinearSeamVertex(left.result->rings[0],
                              {cutpoly::Rational(5), cutpoly::Rational(1)});
    // Right side splits at a different height.
    insertCollinearSeamVertex(right.result->rings[0],
                              {cutpoly::Rational(5), cutpoly::Rational(7)});
    auto job = twoPieceJob(std::move(left), std::move(right), {5, 0},
                           {5, 10}, "asymmetric-seam", original);
    const auto report = cutpoly::stitchPieces(job);
    check(report.equivalence.digest_match,
          "asymmetric split seam: extra collinear splits leave canonical "
          "one-shot rings");
    for (const auto& ring : report.result.rings) {
      for (std::size_t i = 0; i < ring.points.size(); ++i) {
        const auto& a = ring.points[i];
        const auto& b = ring.points[(i + 1) % ring.points.size()];
        const long double length =
            std::hypot((b.x - a.x).toLongDouble(), (b.y - a.y).toLongDouble());
        check(length > 1e-6L, "asymmetric split seam: no short residual edge");
        if (ring.points.size() >= 3) {
          const auto& prev = ring.points[(i + ring.points.size() - 1) %
                                        ring.points.size()];
          check(!cutpoly::cross(prev, a, b).isZero(),
                "asymmetric split seam: canonical rings have no collinear "
                "vertices");
        }
      }
    }
  }

  // 6) Horizontal seam (cut along y=5) behaves identically.
  {
    cutpoly::Request original{
        layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
        layer({{{0, 2}, {10, 2}, {10, 8}, {0, 8}}}),
        cutpoly::Operation::Intersection};
    cutpoly::Request bottom_request{
        layer({{{0, 0}, {10, 0}, {10, 5}, {0, 5}}}),
        layer({{{0, 2}, {10, 2}, {10, 5}, {0, 5}}}),
        cutpoly::Operation::Intersection};
    cutpoly::Request top_request{
        layer({{{0, 5}, {10, 5}, {10, 10}, {0, 10}}}),
        layer({{{0, 5}, {10, 5}, {10, 8}, {0, 8}}}),
        cutpoly::Operation::Intersection};
    auto job = twoPieceJob(
        stitchedPiece("bottom", rect(0, 0, 10, 5), bottom_request, engine),
        stitchedPiece("top", rect(0, 5, 10, 10), top_request, engine),
        {0, 5}, {10, 5}, "horizontal-seam", original);
    // twoPieceJob labels pieces left/right internally for seam refs; rebuild
    // seam references to the actual piece ids via a custom job.
    job.seams[0].piece_a = "bottom";
    job.seams[0].piece_b = "top";
    const auto report = cutpoly::stitchPieces(job);
    check(report.equivalence.digest_match,
          "horizontal seam: stitched result matches one-shot digest");
    check(std::fabs(area(report.result) - 60.0L) < 1e-12L,
          "horizontal seam: intersection area is 10*6=60");
  }

  // 7) Rejection: inconsistent requests, domains and seam identities.
  {
    cutpoly::Request left_union{
        layer({{{0, 0}, {5, 0}, {5, 10}, {0, 10}}}), layer({}),
        cutpoly::Operation::Union};
    cutpoly::Request right_union{
        layer({{{5, 0}, {10, 0}, {10, 10}, {5, 10}}}), layer({}),
        cutpoly::Operation::Union};
    auto makeBaseJob = [&]() {
      cutpoly::StitchJob job;
      job.pieces.push_back(
          stitchedPiece("left", rect(0, 0, 5, 10), left_union, engine));
      job.pieces.push_back(
          stitchedPiece("right", rect(5, 0, 10, 10), right_union, engine));
      job.seams.push_back({"s1", "left", "right", {5, 0}, {5, 10}});
      return job;
    };

    auto bad = makeBaseJob();
    bad.pieces[1].request.operation = cutpoly::Operation::Intersection;
    // The supplied result metadata now disagrees with the request; drop the
    // snapshot so the cross-piece operation-consistency rule fires first.
    bad.pieces[1].result.reset();
    expectStitchRejection(bad, "operation mismatch");

    bad = makeBaseJob();
    bad.pieces[1].request.subject.fill_rule = cutpoly::FillRule::NonZero;
    bad.pieces[1].result.reset();
    expectStitchRejection(bad, "fill rule mismatch");

    bad = makeBaseJob();
    bad.pieces[1].domain = rect(6, 0, 10, 10);
    expectStitchRejection(bad, "domain gap across seam");

    bad = makeBaseJob();
    bad.seams[0].b = {5, 9};
    expectStitchRejection(bad, "seam segment does not match domain edge");

    bad = makeBaseJob();
    bad.seams[0].piece_b = "ghost";
    expectStitchRejection(bad, "seam references unknown piece");

    bad = makeBaseJob();
    bad.seams.push_back(bad.seams[0]);
    expectStitchRejection(bad, "duplicate seam identity");

    bad = makeBaseJob();
    bad.pieces[1].domain = rect(4, 0, 10, 10);
    expectStitchRejection(bad, "overlapping piece domains");

    bad = makeBaseJob();
    cutpoly::Request wide{
        layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}), layer({}),
        cutpoly::Operation::Union};
    bad.pieces[0].result = engine.overlay(wide);  // points outside left domain
    expectStitchRejection(bad, "result outside declared coordinate domain");

    bad = makeBaseJob();
    bad.seams[0].b = {6, 10};
    expectStitchRejection(bad, "non-axis-aligned seam");

    bool member_api_works = false;
    try {
      const auto good = makeBaseJob();
      const auto via_member = engine.stitchPieces(good);
      member_api_works = via_member.result.rings.size() == 1 &&
                         via_member.seams.size() == 1;
    } catch (...) {
      member_api_works = false;
    }
    check(member_api_works, "Engine::stitchPieces member API is available");
  }

  // 8) JSON protocol round trip, including embedded result snapshots and the
  //    report envelope.
  {
    cutpoly::Request original{
        layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
        layer({{{4, 2}, {6, 2}, {6, 8}, {4, 8}}}),
        cutpoly::Operation::Difference};
    const auto split = cutpoly::splitRequestAxis(original, 'x', 5);
    auto job = cutpoly::stitchJobFromSplit(split);
    const std::string job_json = cutpoly::stitchJobToJson(job, false);
    const auto parsed_job = cutpoly::stitchJobFromJson(job_json);
    const auto report = cutpoly::stitchPieces(parsed_job);
    check(report.equivalence.digest_match,
          "stitch job JSON round trip preserves the split workflow");

    auto with_results = job;
    for (auto& piece : with_results.pieces) {
      cutpoly::Engine local;
      piece.result = local.overlay(piece.request);
    }
    const std::string embedded_json =
        cutpoly::stitchJobToJson(with_results, true);
    const auto reparsed = cutpoly::stitchJobFromJson(embedded_json);
    check(reparsed.pieces[0].result.has_value() &&
              reparsed.pieces[1].result.has_value(),
          "embedded piece result snapshots parse back");
    const auto embedded_report = cutpoly::stitchPieces(reparsed);
    check(embedded_report.equivalence.digest_match,
          "stitch with embedded result snapshots matches one-shot");

    const std::string result_json =
        cutpoly::resultToJson(engine.overlay(original), false);
    const auto parsed_result = cutpoly::resultFromJson(result_json);
    check(parsed_result.digest == engine.overlay(original).digest &&
              parsed_result.rings.size() == 2,
          "resultFromJson preserves exact rings and digest");

    const std::string report_json = cutpoly::stitchReportToJson(report, false);
    check(report_json.find("\"digest_match\":true") != std::string::npos &&
              report_json.find("\"action\":\"canceled\"") != std::string::npos &&
              report_json.find("\"result\":") != std::string::npos,
          "stitch report JSON carries decisions, equivalence and result");
  }
}

// Deterministic LCG so randomized property checks are reproducible.
struct Rng {
  std::uint64_t state;
  explicit Rng(std::uint64_t seed) : state(seed) {}
  std::int64_t nextInt(std::int64_t low, std::int64_t high) {
    state = state * 6364136223846793005ULL + 1442695040888963407ULL;
    const std::uint64_t span = static_cast<std::uint64_t>(high - low + 1);
    return low + static_cast<std::int64_t>((state >> 33) % span);
  }
  bool chance(double p) {
    state = state * 6364136223846793005ULL + 1442695040888963407ULL;
    return static_cast<double>((state >> 33) % 100000) / 100000.0 < p;
  }
};

void stitchingRandomizedProperty() {
  cutpoly::Engine engine;
  Rng rng(20261203ULL);
  const cutpoly::Operation operations[] = {
      cutpoly::Operation::Union, cutpoly::Operation::Intersection,
      cutpoly::Operation::Difference, cutpoly::Operation::Xor};

  for (int iteration = 0; iteration < 90; ++iteration) {
    cutpoly::Request original;
    original.operation = operations[iteration % 4];
    original.subject.fill_rule =
        (iteration % 3 == 0) ? cutpoly::FillRule::NonZero
                             : cutpoly::FillRule::EvenOdd;
    original.clip.fill_rule = cutpoly::FillRule::EvenOdd;

    // Subject: one big rectangle plus 0-2 extra rectangles; sometimes a hole
    // ring (even-odd) to exercise seams crossed by holes.
    const std::int64_t sx0 = rng.nextInt(0, 3);
    const std::int64_t sy0 = rng.nextInt(0, 3);
    const std::int64_t sx1 = rng.nextInt(17, 22);
    const std::int64_t sy1 = rng.nextInt(17, 22);
    original.subject.rings.push_back(
        {{sx0, sy0}, {sx1, sy0}, {sx1, sy1}, {sx0, sy1}});
    if (iteration % 5 == 0 && original.subject.fill_rule ==
                                 cutpoly::FillRule::EvenOdd) {
      const std::int64_t hx0 = rng.nextInt(sx0 + 1, sx1 - 6);
      const std::int64_t hy0 = rng.nextInt(sy0 + 1, sy1 - 6);
      const std::int64_t hx1 = hx0 + rng.nextInt(3, 7);
      const std::int64_t hy1 = hy0 + rng.nextInt(3, 7);
      if (hx1 < sx1 - 1 && hy1 < sy1 - 1) {
        original.subject.rings.push_back(
            {{hx0, hy0}, {hx1, hy0}, {hx1, hy1}, {hx0, hy1}});
      }
    }
    for (int r = 0; r < rng.nextInt(0, 2); ++r) {
      const std::int64_t x0 = rng.nextInt(0, 14);
      const std::int64_t y0 = rng.nextInt(0, 14);
      const std::int64_t x1 = rng.nextInt(x0 + 2, 22);
      const std::int64_t y1 = rng.nextInt(y0 + 2, 22);
      original.subject.rings.push_back(
          {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}});
    }

    // Clip: 0-3 random rectangles (sometimes empty).
    for (int r = 0; r < rng.nextInt(0, 3); ++r) {
      const std::int64_t x0 = rng.nextInt(-2, 16);
      const std::int64_t y0 = rng.nextInt(-2, 16);
      const std::int64_t x1 = rng.nextInt(x0 + 2, 24);
      const std::int64_t y1 = rng.nextInt(y0 + 2, 24);
      original.clip.rings.push_back(
          {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}});
    }

    const char axis = (iteration % 2 == 0) ? 'x' : 'y';
    // Bounding box over all coordinates; pick an interior integer cut.
    std::int64_t lo = 999;
    std::int64_t hi = -999;
    const auto scan = [&](const cutpoly::Layer& layer) {
      for (const auto& ring : layer.rings) {
        for (const auto& point : ring) {
          const std::int64_t value = axis == 'x' ? point.x : point.y;
          lo = std::min(lo, value);
          hi = std::max(hi, value);
        }
      }
    };
    scan(original.subject);
    scan(original.clip);
    if (hi - lo < 4) continue;
    const std::int64_t cut = rng.nextInt(lo + 1, hi - 1);

    cutpoly::SplitPieces split;
    try {
      split = cutpoly::splitRequestAxis(original, axis, cut);
    } catch (const std::exception& error) {
      check(false, ("random split threw: " + std::string(error.what())).c_str());
      continue;
    }
    cutpoly::StitchJob job = cutpoly::stitchJobFromSplit(split);
    // Exercise the primary library workflow: caller computes each piece
    // overlay and supplies the snapshots.
    for (auto& piece : job.pieces) {
      piece.result = engine.overlay(piece.request);
    }

    cutpoly::StitchReport report;
    try {
      report = cutpoly::stitchPieces(job);
    } catch (const std::exception& error) {
      check(false, ("random stitch threw for iteration " +
                    std::to_string(iteration) + ": " + error.what() +
                    "\nrequest: " + cutpoly::requestToJson(original, false))
                       .c_str());
      continue;
    }

    const cutpoly::Result one_shot = engine.overlay(original);
    const bool area_ok =
        totalDoubleArea(report.result) == totalDoubleArea(one_shot);
    const bool digest_ok = report.result.digest == one_shot.digest;
    const bool edges_ok =
        boundaryEdgeSet(report.result) == boundaryEdgeSet(one_shot);
    const auto verification = engine.verify(original, report.result, 16);
    if (!area_ok || !edges_ok || !verification.ok || !digest_ok) {
      std::cerr << "RANDOM STITCH MISMATCH iteration=" << iteration
                << " axis=" << axis << " cut=" << cut << " operation="
                << cutpoly::toString(original.operation)
                << " area_match=" << report.equivalence.area_match
                << " digest_match=" << report.equivalence.digest_match
                << " edges_match=" << edges_ok
                << " verify_ok=" << verification.ok << "\n";
      std::cerr << "original request: "
                << cutpoly::requestToJson(original, true) << "\n";
      std::cerr << "merged digest=" << report.result.digest
                << " one-shot digest=" << one_shot.digest << "\n";
      check(false,
            "randomized split/stitch matches one-shot area, boundary edges "
            "and canonical rings");
    }
  }
}

// Rational-valued seam segmentation (a feature junction at y=1/2 and
// y=5/2 on the cut line) must partition exactly and still rebuild the
// one-shot canonical result.
void stitchingRationalSeamSplits() {
  cutpoly::Engine engine;
  cutpoly::Request original{
      layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}), layer({}),
      cutpoly::Operation::Union};
  cutpoly::Request left_request{
      layer({{{0, 0}, {5, 0}, {5, 10}, {0, 10}}}), layer({}),
      cutpoly::Operation::Union};
  cutpoly::Request right_request{
      layer({{{5, 0}, {10, 0}, {10, 10}, {5, 10}}}), layer({}),
      cutpoly::Operation::Union};
  auto left = stitchedPiece("left", rect(0, 0, 5, 10), left_request, engine);
  auto right =
      stitchedPiece("right", rect(5, 0, 10, 10), right_request, engine);
  const cutpoly::Rational half(cutpoly::BigInt(1), cutpoly::BigInt(2));
  const cutpoly::Rational five_halves(cutpoly::BigInt(5),
                                      cutpoly::BigInt(2));
  insertCollinearSeamVertex(left.result->rings[0],
                            {cutpoly::Rational(5), half});
  insertCollinearSeamVertex(right.result->rings[0],
                            {cutpoly::Rational(5), five_halves});
  auto job = twoPieceJob(std::move(left), std::move(right), {5, 0}, {5, 10},
                         "rational-seam", original);
  const auto report = cutpoly::stitchPieces(job);
  check(report.equivalence.checked && report.equivalence.digest_match,
        "rational seam splits reconstruct the exact one-shot rings");
  check(report.seams[0].canceled_intervals == 3 &&
            report.seams[0].retained_intervals == 0,
        "rational partition coordinates produce three canceled intervals");
  check(report.result.rings.size() == 1 &&
            report.result.rings[0].points.size() == 4,
        "rational seam vertices collapse to the four outer corners");
}

}  // namespace

int main() {
  rectangles();
  rationalCrossing();
  holeAndTouch();
  selfIntersectionAndFill();
  canonicalAndProtocol();
  largeIntegers();
  invalidInput();
  stitchingCanonicalCases();
  stitchingRandomizedProperty();
  stitchingRationalSeamSplits();
  if (failures != 0) {
    std::cerr << failures << " test assertions failed\n";
    return 1;
  }
  std::cout << "all cutpoly native assertions passed\n";
  return 0;
}

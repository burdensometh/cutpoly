#include "cutpoly/engine.hpp"
#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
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

// --- Spatial candidate index tests -----------------------------------------

using cutpoly::internal::buildCandidatePairs;
using cutpoly::internal::buildExhaustiveCandidatePairs;
using cutpoly::internal::node;
using cutpoly::internal::SourceSegment;

SourceSegment segment(std::int64_t ax, std::int64_t ay, std::int64_t bx,
                      std::int64_t by, std::size_t id,
                      std::size_t which_layer = 0, std::size_t which_ring = 0,
                      std::size_t which_edge = 0) {
  return {{ax, ay}, {bx, by}, which_layer, which_ring, which_edge, id};
}

bool boxesOverlap(const SourceSegment& lhs, const SourceSegment& rhs) {
  return std::max(lhs.a.x, lhs.b.x) >= std::min(rhs.a.x, rhs.b.x) &&
         std::max(rhs.a.x, rhs.b.x) >= std::min(lhs.a.x, lhs.b.x) &&
         std::max(lhs.a.y, lhs.b.y) >= std::min(rhs.a.y, rhs.b.y) &&
         std::max(rhs.a.y, rhs.b.y) >= std::min(lhs.a.y, lhs.b.y);
}

using PairKey = std::pair<std::size_t, std::size_t>;

std::set<PairKey> pairSet(const std::vector<cutpoly::internal::CandidatePair>& pairs) {
  std::set<PairKey> keys;
  for (const auto& pair : pairs) {
    check(pair.first < pair.second, "candidate pair stores ordered distinct ids");
    keys.insert({pair.first, pair.second});
  }
  return keys;
}

// Any geometrically intersecting pair necessarily has overlapping bounding
// boxes; the index must retain every bbox-overlapping pair.
void indexKeepsEveryOverlappingBoxPair() {
  std::vector<SourceSegment> segments;
  // Wide spread of disjoint little segments plus a few crossing ones, large
  // enough to force the grid path (more than the brute-force threshold).
  for (std::size_t i = 0; i < 80; ++i) {
    const auto base = static_cast<std::int64_t>(i * 37);
    segments.push_back(segment(base, base, base + 5, base + 5, segments.size()));
  }
  segments.push_back(segment(-50, -50, 4000, 4000, segments.size()));
  segments.push_back(segment(-50, 4000, 4000, -50, segments.size()));
  segments.push_back(segment(100, 1000, 3000, 1000, segments.size()));
  segments.push_back(segment(2000, -100, 2000, 3500, segments.size()));

  const auto indexed = pairSet(buildCandidatePairs(segments));
  const auto exhaustive = pairSet(buildExhaustiveCandidatePairs(segments));
  check(indexed.size() < exhaustive.size(), "index prunes disjoint pairs");
  for (std::size_t i = 0; i < segments.size(); ++i) {
    for (std::size_t j = i + 1; j < segments.size(); ++j) {
      if (boxesOverlap(segments[i], segments[j])) {
        check(indexed.contains({i, j}),
              "bounding-box-overlapping pair is never pruned by the index");
      }
    }
  }
  for (const auto& key : indexed) {
    check(exhaustive.contains(key), "index never emits a non-existent pair");
  }
}

void indexIsDeterministic() {
  std::vector<SourceSegment> segments;
  for (std::size_t i = 0; i < 100; ++i) {
    const auto x = static_cast<std::int64_t>((i * 53) % 900);
    const auto y = static_cast<std::int64_t>((i * 29) % 900);
    segments.push_back(segment(x, y, x + 40, y + 40, segments.size()));
  }
  const auto first = buildCandidatePairs(segments);
  const auto second = buildCandidatePairs(segments);
  check(first == second, "candidate index output is repeatable");
  for (std::size_t i = 1; i < first.size(); ++i) {
    check(first[i - 1].first < first[i].first ||
              (first[i - 1].first == first[i].first &&
               first[i - 1].second < first[i].second),
          "candidate pairs are emitted in sorted order");
  }
}

// A long edge spanning many grid cells must still meet every short edge it
// crosses, even when the short edges sit in buckets far from its endpoints.
void crossBucketLongEdges() {
  cutpoly::Request request;
  request.operation = cutpoly::Operation::Intersection;
  request.subject.rings.push_back({{0, 0}, {1000, 0}, {1000, 4}, {0, 4}});
  for (std::size_t i = 0; i < 20; ++i) {
    const auto x = static_cast<std::int64_t>(30 + i * 45);
    request.clip.rings.push_back(
        {{x, -20}, {x + 3, -20}, {x + 3, 20}, {x, 20}});
  }
  cutpoly::Engine engine;
  const auto result = engine.overlay(request);
  check(result.statistics.exact_intersections >= 20,
        "long horizontal edge nodes all cross-bucket vertical edges");
  check(engine.verify(request, result, 48).ok,
        "cross-bucket long edge result verifies");
}

// Collinear overlaps whose shared run crosses several cells must still be
// reported as collinear overlap contacts and split the segments.
void collinearOverlapAcrossCells() {
  cutpoly::Request request;
  request.operation = cutpoly::Operation::Intersection;
  // Enough rings (40 segments) to leave the small-input exhaustive path.
  for (std::size_t lane = 0; lane < 5; ++lane) {
    const auto y = static_cast<std::int64_t>(lane * 200 + 100);
    request.subject.rings.push_back({{0, y}, {900, y}, {900, y + 40}, {0, y + 40}});
    request.clip.rings.push_back(
        {{300, y}, {1200, y}, {1200, y + 40}, {300, y + 40}});
  }
  cutpoly::Engine engine;
  const auto result = engine.overlay(request);
  std::size_t overlaps = 0;
  for (const auto& contact : result.contacts) {
    if (contact.kind == cutpoly::ContactKind::CollinearOverlap) ++overlaps;
  }
  // Each lane shares two horizontal edges (bottom and top) with the clip.
  check(overlaps == 10,
        "multi-cell collinear overlaps are all reported as contacts");
  check(engine.verify(request, result, 48).ok,
        "collinear overlap across cells verifies");
}

// Many edges meeting at one point (high valence): every incident segment must
// be noded at the shared point regardless of which bucket its body lands in.
void samePointHighValence() {
  cutpoly::Request request;
  request.operation = cutpoly::Operation::Union;
  constexpr cutpoly::IntPoint center{1000, 1000};
  std::set<std::pair<std::int64_t, std::int64_t>> used;
  std::vector<cutpoly::IntPoint> outer;
  for (std::int64_t i = 0; i < 25; ++i) {
    const auto px = static_cast<std::int64_t>(1000 + (i * 37 % 500) - 250);
    const auto py = static_cast<std::int64_t>(1000 + (i * 53 % 500) - 250);
    if (used.insert({px, py}).second && (px != center.x || py != center.y)) {
      outer.push_back({px, py});
    }
  }
  // Each triangle shares the center vertex, fanning out into different buckets.
  for (std::size_t i = 0; i + 1 < outer.size(); ++i) {
    request.subject.rings.push_back({center, outer[i], outer[i + 1]});
  }
  check(request.subject.rings.size() * 4 > 32,
        "high-valence fixture is large enough for the grid path");
  cutpoly::Engine engine;
  const auto result = engine.overlay(request);
  check(result.statistics.exact_intersections >= request.subject.rings.size(),
        "all edges incident on the shared high-valence point are noded");
  check(engine.verify(request, result, 40).ok,
        "high-valence shared point result verifies");
}

// Disjoint workload: the index must remove nearly all exact intersection
// calls while leaving the output identical to the exhaustive reference.
void disjointWorkloadPruned() {
  cutpoly::Request request;
  request.operation = cutpoly::Operation::Union;
  for (std::size_t row = 0; row < 8; ++row) {
    for (std::size_t col = 0; col < 8; ++col) {
      const auto x = static_cast<std::int64_t>(col * 100);
      const auto y = static_cast<std::int64_t>(row * 100);
      request.subject.rings.push_back(
          {{x, y}, {x + 10, y}, {x + 10, y + 10}, {x, y + 10}});
      request.clip.rings.push_back(
          {{x + 50, y + 50}, {x + 60, y + 50}, {x + 60, y + 60}, {x + 50, y + 60}});
    }
  }
  cutpoly::Engine engine;
  const auto indexed = engine.overlay(request);
  check(indexed.statistics.candidate_pairs <
            indexed.statistics.input_segments * 2,
        "disjoint workload candidate count stays linear");
  check(indexed.statistics.exact_intersections == 0,
        "no exact intersection is reported for fully disjoint geometry");

  setenv("CUTPOLY_CANDIDATE_MODE", "brute", 1);
  const auto exhaustive = engine.overlay(request);
  unsetenv("CUTPOLY_CANDIDATE_MODE");
  check(indexed.digest == exhaustive.digest,
        "indexed and exhaustive runs produce the same canonical digest");
  check(indexed.rings.size() == exhaustive.rings.size(),
        "indexed and exhaustive runs produce the same ring count");
  check(indexed.contacts.size() == exhaustive.contacts.size(),
        "indexed and exhaustive runs produce the same contacts");
  check(indexed.statistics.atomic_edges == exhaustive.statistics.atomic_edges &&
            indexed.statistics.output_rings == exhaustive.statistics.output_rings,
        "geometric statistics match the exhaustive reference");
}

// Differential fuzz: random geometry through both paths must produce identical
// noding output; the index candidate set must be a subset of the exhaustive
// set and a superset of all bbox-overlapping pairs.
void differentialFuzz() {
  std::mt19937_64 rng(0xC0170013ULL);
  std::uniform_int_distribution<std::int64_t> coord(-2000, 2000);
  std::uniform_int_distribution<std::int64_t> size_dist(2, 300);
  cutpoly::Engine engine;
  for (int iteration = 0; iteration < 80; ++iteration) {
    cutpoly::Request request;
    request.operation = static_cast<cutpoly::Operation>(iteration % 4);
    request.subject.fill_rule =
        (iteration % 2) ? cutpoly::FillRule::NonZero : cutpoly::FillRule::EvenOdd;
    const std::size_t ring_count = 4 + (rng() % 10);
    for (std::size_t r = 0; r < ring_count; ++r) {
      const std::int64_t x = coord(rng);
      const std::int64_t y = coord(rng);
      const std::int64_t width = size_dist(rng);
      const std::int64_t height = size_dist(rng);
      cutpoly::IntRing ring = {{x, y},
                               {x + width, y},
                               {x + width, y + height},
                               {x, y + height}};
      (r % 2 == 0 ? request.subject.rings : request.clip.rings)
          .push_back(std::move(ring));
    }

    const auto indexed = engine.overlay(request);
    setenv("CUTPOLY_CANDIDATE_MODE", "brute", 1);
    const auto exhaustive = engine.overlay(request);
    unsetenv("CUTPOLY_CANDIDATE_MODE");
    check(indexed.digest == exhaustive.digest,
          "fuzz: indexed digest matches exhaustive reference");
    check(indexed.contacts.size() == exhaustive.contacts.size() &&
              indexed.statistics.exact_intersections ==
                  exhaustive.statistics.exact_intersections &&
              indexed.statistics.atomic_edges ==
                  exhaustive.statistics.atomic_edges,
          "fuzz: contacts and geometric statistics match the reference");
    check(indexed.statistics.candidate_pairs <=
              exhaustive.statistics.candidate_pairs,
          "fuzz: index never increases candidate pair count");
    check(engine.verify(request, indexed, 24).ok,
          "fuzz: indexed result passes independent verification");
  }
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
  indexKeepsEveryOverlappingBoxPair();
  indexIsDeterministic();
  crossBucketLongEdges();
  collinearOverlapAcrossCells();
  samePointHighValence();
  disjointWorkloadPruned();
  differentialFuzz();
  if (failures != 0) {
    std::cerr << failures << " test assertions failed\n";
    return 1;
  }
  std::cout << "all cutpoly native assertions passed\n";
  return 0;
}

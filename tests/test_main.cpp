#include "cutpoly/engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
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

std::vector<std::string> witnessSignatures(const cutpoly::Result& result) {
  auto edgeSignature = [](const cutpoly::IntPoint& a,
                          const cutpoly::IntPoint& b) {
    cutpoly::IntPoint lo = a;
    cutpoly::IntPoint hi = b;
    if (hi.x < lo.x || (hi.x == lo.x && hi.y < lo.y)) std::swap(lo, hi);
    return std::to_string(lo.x) + "," + std::to_string(lo.y) + "|" +
           std::to_string(hi.x) + "," + std::to_string(hi.y);
  };
  std::vector<std::string> signatures;
  for (const auto& witness : result.t_witnesses) {
    signatures.push_back(cutpoly::pointKey(witness.point) + "|" +
                        edgeSignature(witness.hit_edge.a, witness.hit_edge.b) + "|" +
                        edgeSignature(witness.terminating_edge.a,
                                      witness.terminating_edge.b) + "|" +
                        std::to_string(witness.on_result_edge) + "|" +
                        (witness.result_edge.has_value()
                             ? std::to_string(witness.result_edge->ring) + ":" +
                                   std::to_string(witness.result_edge->edge)
                             : "-"));
  }
  std::sort(signatures.begin(), signatures.end());
  return signatures;
}

void tContactWitnesses() {
  cutpoly::Engine engine;
  // Classic T: the subject's bottom edge is struck at its interior by two clip
  // edges whose endpoints terminate on it; the clip top span is collinear.
  const cutpoly::Request unionRequest{
      layer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
      layer({{{4, 0}, {4, -5}, {8, -5}, {8, 0}}}),
      cutpoly::Operation::Union};
  const cutpoly::Result unionResult = engine.overlay(unionRequest);
  check(unionResult.t_witnesses.size() == 2,
        "union reports two T-contact witnesses");

  const cutpoly::RationalPoint p4{cutpoly::Rational(4), cutpoly::Rational(0)};
  const cutpoly::RationalPoint p8{cutpoly::Rational(8), cutpoly::Rational(0)};
  const auto at4 = cutpoly::findTContactWitnesses(unionResult, p4);
  check(at4.size() == 1, "exact point lookup finds the witness at (4,0)");
  const cutpoly::TContactWitness& w4 = at4.front();
  check(w4.point == p4, "witness contact point uses exact coordinates");

  check(w4.hit_edge.layer == 0 && w4.hit_edge.ring == 0 &&
            w4.hit_edge.edge == 0,
        "hit edge resolves to subject ring 0 edge 0");
  check(w4.hit_edge.a == cutpoly::IntPoint{0, 0} &&
            w4.hit_edge.b == cutpoly::IntPoint{10, 0},
        "hit edge records the verbatim original subject edge endpoints");
  check(w4.hit_edge.contact_interior && !w4.hit_edge.contact_at_a &&
            !w4.hit_edge.contact_at_b,
        "the hit edge contains the contact strictly in its interior");
  check(w4.hit_edge.contact_t ==
            cutpoly::Rational(cutpoly::BigInt(2), cutpoly::BigInt(5)),
        "hit edge contact parameter is the exact rational 2/5");

  check(w4.terminating_edge.layer == 1 &&
            w4.terminating_edge.ring == 0 && w4.terminating_edge.edge == 0,
        "terminating edge resolves to clip ring 0 edge 0");
  check(w4.terminating_edge.a == cutpoly::IntPoint{4, 0} &&
            w4.terminating_edge.b == cutpoly::IntPoint{4, -5},
        "terminating edge records the verbatim original clip edge endpoints");
  check(w4.terminating_edge.contact_at_a &&
            !w4.terminating_edge.contact_at_b &&
            w4.terminating_edge.contact_t == cutpoly::Rational(0),
        "the contact is the terminating edge's first endpoint at t=0");

  check(w4.on_result_edge && w4.result_edge.has_value() &&
            w4.result_edge->ring == 0 && w4.result_edge->edge == 0,
        "union T point is on visible result ring 0 edge 0");
  check(w4.hit_edge.survives_at_contact &&
            w4.terminating_edge.survives_at_contact,
        "both role edges contribute selected atoms at the union contact");

  // Difference keeps the subject square; collinear normalization removes the
  // T points from the ring vertices but the straight bottom result edge still
  // spans both contacts.
  cutpoly::Request differenceRequest = unionRequest;
  differenceRequest.operation = cutpoly::Operation::Difference;
  const cutpoly::Result differenceResult = engine.overlay(differenceRequest);
  check(differenceResult.rings.size() == 1 &&
            differenceResult.rings[0].points.size() == 4,
        "difference normalizes the struck edge to four corner vertices");
  bool p4_is_ring_vertex = false;
  for (const auto& point : differenceResult.rings[0].points) {
    if (point == p4) p4_is_ring_vertex = true;
  }
  check(!p4_is_ring_vertex,
        "the collinear T point is removed from normalized ring vertices");
  const auto differenceAt4 =
      cutpoly::findTContactWitnesses(differenceResult, p4);
  check(differenceAt4.size() == 1 && differenceAt4.front().on_result_edge,
        "a normalized-away collinear T point still locates on a visible result edge");
  check(differenceAt4.front().result_edge.has_value() &&
            differenceAt4.front().result_edge->ring == 0 &&
            differenceAt4.front().result_edge->edge == 0,
        "the visible edge is the normalized (0,0)-(10,0) bottom edge");
  check(differenceAt4.front().hit_edge.survives_at_contact,
        "the hit subject edge survives the difference");
  check(!differenceAt4.front().terminating_edge.survives_at_contact,
        "the terminating clip edge is canceled in the difference");

  // Touch-only intersection has zero area: no result rings, so every T witness
  // must report the contact on canceled input edges.
  cutpoly::Request intersectionRequest = unionRequest;
  intersectionRequest.operation = cutpoly::Operation::Intersection;
  const cutpoly::Result intersectionResult = engine.overlay(intersectionRequest);
  check(intersectionResult.rings.empty(),
        "touch-only intersection produces no area rings");
  for (const auto& point : {p4, p8}) {
    const auto matches =
        cutpoly::findTContactWitnesses(intersectionResult, point);
    check(matches.size() == 1 && !matches.front().on_result_edge &&
              !matches.front().result_edge.has_value(),
          "intersection T witness distinguishes a canceled input edge");
    check(!matches.front().hit_edge.survives_at_contact &&
              !matches.front().terminating_edge.survives_at_contact,
          "no role atom is selected for the touch-only intersection");
  }

  // Ordinary endpoint-to-endpoint corner contact must remain endpoint_touch
  // and must never produce a T witness.
  const cutpoly::Request cornerRequest{
      layer({{{0, 0}, {2, 0}, {2, 2}, {0, 2}}}),
      layer({{{2, 2}, {4, 2}, {4, 4}, {2, 4}}}),
      cutpoly::Operation::Union};
  const cutpoly::Result cornerResult = engine.overlay(cornerRequest);
  check(cornerResult.t_witnesses.empty(),
        "corner endpoint touch produces no T witnesses");
  bool endpointTouchSeen = false;
  bool tJunctionSeen = false;
  const cutpoly::RationalPoint cornerPoint{cutpoly::Rational(2),
                                          cutpoly::Rational(2)};
  for (const auto& contact : cornerResult.contacts) {
    if (contact.kind == cutpoly::ContactKind::EndpointTouch &&
        contact.point == cornerPoint) {
      endpointTouchSeen = true;
    }
    if (contact.kind == cutpoly::ContactKind::TJunction) tJunctionSeen = true;
  }
  check(endpointTouchSeen && !tJunctionSeen,
        "corner contact is classified endpoint_touch, not t_junction");

  // Changing input order must not change the witness classification: swap the
  // layers (symmetric union), rotate ring starts, and reverse traversal.
  const std::vector<std::string> baseSignature = witnessSignatures(unionResult);
  cutpoly::Request swappedLayers = unionRequest;
  std::swap(swappedLayers.subject, swappedLayers.clip);
  check(witnessSignatures(engine.overlay(swappedLayers)) == baseSignature,
        "swapping subject and clip order keeps T witness classification");

  cutpoly::Request rotatedSubject = unionRequest;
  {
    auto& ring = rotatedSubject.subject.rings[0];
    const cutpoly::IntPoint first = ring.front();
    ring.erase(ring.begin());
    ring.push_back(first);
  }
  check(witnessSignatures(engine.overlay(rotatedSubject)) == baseSignature,
        "rotating the subject ring start keeps T witness classification");

  cutpoly::Request reversedSubject = unionRequest;
  std::reverse(reversedSubject.subject.rings[0].begin(),
               reversedSubject.subject.rings[0].end());
  check(witnessSignatures(engine.overlay(reversedSubject)) == baseSignature,
        "reversing the subject ring keeps T witness classification");

  cutpoly::Request rotatedClip = unionRequest;
  {
    auto& ring = rotatedClip.clip.rings[0];
    const cutpoly::IntPoint first = ring.front();
    ring.erase(ring.begin());
    ring.push_back(first);
  }
  check(witnessSignatures(engine.overlay(rotatedClip)) == baseSignature,
        "rotating the clip ring start keeps T witness classification");

  // Persistence: serialize the result and reopen it; the witness query must
  // still answer with the same evidence.
  const std::string resultJson = cutpoly::resultToJson(unionResult, false);
  const cutpoly::Result reloaded = cutpoly::resultFromJson(resultJson);
  check(reloaded.t_witnesses.size() == unionResult.t_witnesses.size(),
        "result snapshot round-trip preserves every T witness");
  const auto reloadedAt4 = cutpoly::findTContactWitnesses(reloaded, p4);
  check(reloadedAt4.size() == 1, "a reopened result still answers the witness query");
  const bool sameResultRef =
      reloadedAt4.front().result_edge.has_value() == w4.result_edge.has_value() &&
      (!reloadedAt4.front().result_edge.has_value() ||
       (reloadedAt4.front().result_edge->ring == w4.result_edge->ring &&
        reloadedAt4.front().result_edge->edge == w4.result_edge->edge));
  check(reloadedAt4.front().key == w4.key &&
            reloadedAt4.front().hit_edge.a == w4.hit_edge.a &&
            reloadedAt4.front().hit_edge.b == w4.hit_edge.b &&
            reloadedAt4.front().terminating_edge.a == w4.terminating_edge.a &&
            reloadedAt4.front().terminating_edge.b == w4.terminating_edge.b &&
            reloadedAt4.front().on_result_edge == w4.on_result_edge &&
            sameResultRef,
        "reopened witness retains exact point, original edges and visibility");

  const std::string witnessJson = cutpoly::witnessesToJson(at4, false);
  check(witnessJson.find("hit_edge") != std::string::npos &&
            witnessJson.find("terminating_edge") != std::string::npos &&
            witnessJson.find("2/5") != std::string::npos &&
            witnessJson.find("on_result_edge") != std::string::npos,
        "witness JSON exposes both original edges, exact parameter and visibility");

  const auto viaRequest = engine.inspectTContacts(unionRequest, p8);
  check(viaRequest.size() == 1 &&
            viaRequest.front().terminating_edge.edge == 2 &&
            viaRequest.front().terminating_edge.a == cutpoly::IntPoint{8, -5} &&
            viaRequest.front().terminating_edge.b == cutpoly::IntPoint{8, 0} &&
            viaRequest.front().terminating_edge.contact_at_b,
        "Engine::inspectTContacts queries a request directly with exact point");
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
  tContactWitnesses();
  if (failures != 0) {
    std::cerr << failures << " test assertions failed\n";
    return 1;
  }
  std::cout << "all cutpoly native assertions passed\n";
  return 0;
}

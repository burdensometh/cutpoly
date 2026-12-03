// Native assertions for the rational cross-layer projection feature.
// Every geometry check is exact (canonical Rational), mirroring the contract
// that projection and noding must never rely on floating-point rounding.
#include "cutpoly/engine.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
  if (!condition) {
    ++failures;
    std::cerr << "FAIL: " << message << "\n";
  }
}

cutpoly::Layer integerLayer(std::initializer_list<cutpoly::IntRing> rings,
                            cutpoly::FillRule fill = cutpoly::FillRule::EvenOdd) {
  return {std::vector<cutpoly::IntRing>(rings), fill};
}

bool hasContactAt(const cutpoly::Result& result, cutpoly::ContactKind kind,
                  const std::string& x, const std::string& y) {
  for (const auto& contact : result.contacts) {
    if (contact.kind != kind) continue;
    if (contact.point.x.str() == x && contact.point.y.str() == y) return true;
  }
  return false;
}

bool hasRingPoint(const cutpoly::Result& result, const std::string& x,
                  const std::string& y) {
  for (const auto& ring : result.rings) {
    for (const auto& point : ring.points) {
      if (point.x.str() == x && point.y.str() == y) return true;
    }
  }
  return false;
}

cutpoly::Request scenarioB() {
  // Subject is the target frame: [0,10] x [0,10].
  // Clip is authored in its own units and mapped by
  //   target = (1/2) * source + (1, 1).
  //   P(0,-4) -> (1,-1)      Q(6,8) -> (4,5)      R(-4,8) -> (-1,5)
  // The mapped triangle crosses the square boundary at four exact rational
  // points: (0,2), (2/3,0), (3/2,0), (0,5).
  cutpoly::Request request{
      integerLayer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
      integerLayer({{{0, -4}, {6, 8}, {-4, 8}}}),
      cutpoly::Operation::Intersection};
  request.projection = cutpoly::Projection{
      cutpoly::ProjectionLayer::Clip,
      cutpoly::Rational(cutpoly::BigInt(1), cutpoly::BigInt(2)),
      cutpoly::Rational(1), cutpoly::Rational(1)};
  return request;
}

void rationalTextParsing() {
  check(cutpoly::Rational::parseText("3/2") ==
            cutpoly::Rational(cutpoly::BigInt(3), cutpoly::BigInt(2)),
        "parseText accepts n/d");
  check(cutpoly::Rational::parseText("0.5") ==
            cutpoly::Rational(cutpoly::BigInt(1), cutpoly::BigInt(2)),
        "parseText converts decimal exactly");
  check(cutpoly::Rational::parseText("1e-3") ==
            cutpoly::Rational(cutpoly::BigInt(1), cutpoly::BigInt(1000)),
        "parseText converts exponent exactly");
  check(cutpoly::Rational::parseText("-4/2").isInteger() &&
            cutpoly::Rational::parseText("-4/2").numerator() == -2,
        "parseText reduces signed fractions");
  check(cutpoly::Rational::parseText("0/5").isZero(),
        "parseText zero fraction is zero");
  bool rejected = false;
  try {
    (void)cutpoly::Rational::parseText("not-a-rational");
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, "malformed rational token is rejected");
  rejected = false;
  try {
    (void)cutpoly::Rational::parseText("1/0");
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, "rational with zero denominator is rejected");
}

void projectionExactCrossings() {
  cutpoly::Engine engine;
  const cutpoly::Request request = scenarioB();
  const cutpoly::Result result = engine.overlay(request);

  check(result.rings.size() == 1, "projected intersection has one ring");
  check(result.projection.has_value(), "result records the applied projection");
  if (result.projection.has_value()) {
    check(result.projection->source == cutpoly::ProjectionLayer::Clip,
          "projection source is clip");
    check(result.projection->scale.str() == "1/2",
          "projection scale survives exactly as 1/2");
    check(result.projection->translate_x.str() == "1" &&
              result.projection->translate_y.str() == "1",
          "projection translation survives exactly");
  }

  // Four exact proper crossings must be witnessed in target coordinates.
  check(hasContactAt(result, cutpoly::ContactKind::ProperCrossing, "0", "2"),
        "exact crossing (0,2) is a proper crossing witness");
  check(hasContactAt(result, cutpoly::ContactKind::ProperCrossing, "2/3", "0"),
        "exact crossing (2/3,0) is a proper crossing witness");
  check(hasContactAt(result, cutpoly::ContactKind::ProperCrossing, "3/2", "0"),
        "exact crossing (3/2,0) is a proper crossing witness");
  check(hasContactAt(result, cutpoly::ContactKind::ProperCrossing, "0", "5"),
        "exact crossing (0,5) is a proper crossing witness");

  // The canonical output ring keeps the non-collinear rational vertices.
  check(hasRingPoint(result, "0", "2"), "ring contains (0,2)");
  check(hasRingPoint(result, "2/3", "0"), "ring contains (2/3,0)");
  check(hasRingPoint(result, "3/2", "0"), "ring contains (3/2,0)");
  check(hasRingPoint(result, "4", "5"), "ring contains mapped clip vertex (4,5)");
  check(hasRingPoint(result, "0", "5"), "ring contains (0,5)");

  // Exact intersection area is 157/12; the stored signed double area is 157/6.
  check(result.rings.size() == 1 &&
            result.rings[0].signed_double_area.str() == "157/6",
        "projected intersection exact signed double area is 157/6");
  long double area = 0.0L;
  for (const auto& ring : result.rings) {
    area += ring.signed_double_area.toLongDouble() / 2.0L;
  }
  check(std::fabs(area - 157.0L / 12.0L) < 1e-12L,
        "projected intersection area is 157/12");

  const auto report = engine.verify(request, result, 40);
  check(report.ok, "projected exact-crossing result verifies");

  const cutpoly::Result again = engine.overlay(request);
  check(again.digest == result.digest,
        "replaying the projected request reproduces the digest");

  const std::string json = cutpoly::resultToJson(result, false);
  check(json.find("\"source_layer\":\"clip\"") != std::string::npos,
        "result JSON explains source layer");
  check(json.find("\"target_layer\":\"subject\"") != std::string::npos,
        "result JSON explains target layer");
  check(json.find("\"scale\":\"1/2\"") != std::string::npos,
        "result JSON carries exact scale string");
}

void nearMissMustNotBecomeContact() {
  cutpoly::Engine engine;
  cutpoly::Request request{
      integerLayer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
      integerLayer({{{0, 0}, {2, 0}, {2, 2}, {0, 2}}}),
      cutpoly::Operation::Intersection};
  // Mapped clip bottom edge sits at y = 1/1000 and its left edge at x = 1/2,
  // a genuine rational gap from every subject boundary (subject is [0,10]^2).
  // Rounding-based projection could snap nearby edges into a contact; the
  // exact kernel must not.
  request.projection = cutpoly::Projection{
      cutpoly::ProjectionLayer::Clip, cutpoly::Rational(1),
      cutpoly::Rational(cutpoly::BigInt(1), cutpoly::BigInt(2)),
      cutpoly::Rational(cutpoly::BigInt(1), cutpoly::BigInt(1000))};

  const cutpoly::Result result = engine.overlay(request);
  check(result.rings.size() == 1, "near-miss clip still yields one ring");
  check(result.contacts.empty(),
        "a 1/1000 gap is not reported as contact or overlap");
  check(result.rings.size() == 1 &&
            result.rings[0].signed_double_area.str() == "8",
        "near-miss intersection keeps clip area 4 (double area 8)");
  check(hasRingPoint(result, "1/2", "1/1000"),
        "exact translated coordinate (1/2,1/1000) survives in output");
  check(engine.verify(request, result, 24).ok, "near-miss result verifies");

  // A much finer rational gap must equally stay a non-contact.
  request.projection->translate_y =
      cutpoly::Rational(cutpoly::BigInt(1), cutpoly::BigInt(1000000000000LL));
  const cutpoly::Result fine = engine.overlay(request);
  check(fine.contacts.empty(), "a 1/10^12 gap is still not a contact");
  check(fine.rings.size() == 1 &&
            fine.rings[0].signed_double_area.str() == "8",
        "fine-gap area is unchanged");
}

void zeroScaleRejectsRequest() {
  cutpoly::Engine engine;
  cutpoly::Request request{
      integerLayer({{{0, 0}, {6, 0}, {6, 5}, {0, 5}}}),
      integerLayer({{{3, -1}, {8, -1}, {8, 3}, {3, 3}}}),
      cutpoly::Operation::Intersection};
  request.projection = cutpoly::Projection{
      cutpoly::ProjectionLayer::Clip, cutpoly::Rational(0),
      cutpoly::Rational(0), cutpoly::Rational(0)};
  bool rejected = false;
  try {
    (void)engine.overlay(request);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, "zero scale rejects the whole overlay request");

  for (const char* json :
       {R"({"operation":"union","subject":{"fill_rule":"even_odd","rings":[[[0,0],[1,0],[0,1]]]},"clip":{"fill_rule":"even_odd","rings":[]},"projection":{"layer":"clip","scale":0}})",
        R"({"operation":"union","subject":{"fill_rule":"even_odd","rings":[[[0,0],[1,0],[0,1]]]},"clip":{"fill_rule":"even_odd","rings":[]},"projection":{"layer":"clip","scale":"0/7"}})",
        R"({"operation":"union","subject":{"fill_rule":"even_odd","rings":[[[0,0],[1,0],[0,1]]]},"clip":{"fill_rule":"even_odd","rings":[]},"projection":{"source":"clip","scale":{"num":0,"den":2}}})"}) {
    const std::string text = json;
    rejected = false;
    try {
      (void)cutpoly::requestFromJson(text);
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    check(rejected, ("zero-scale JSON is rejected: " + text.substr(0, 60)));
  }
}

void noProjectionKeepsBaselineCoordinates() {
  cutpoly::Engine engine;
  // Mirrors samples/overlap.json exactly (clip uses non_zero) so the captured
  // baseline digest is comparable.
  cutpoly::Request request{
      integerLayer({{{0, 0}, {6, 0}, {6, 5}, {0, 5}}}),
      integerLayer({{{3, -1}, {8, -1}, {8, 3}, {3, 3}}},
                  cutpoly::FillRule::NonZero),
      cutpoly::Operation::Intersection};
  const cutpoly::Result result = engine.overlay(request);
  check(!result.projection.has_value(), "unprojected result has no projection");
  check(result.digest == "fnv1a64:e02364cff53f5b46",
        "baseline overlap digest is unchanged by the rational refactor");
  const std::string json = cutpoly::resultToJson(result, false);
  check(json.find("\"active\":false") != std::string::npos,
        "unprojected result explicitly explains inactive projection");
  check(engine.verify(request, result, 24).ok, "baseline overlap still verifies");
}

void inspectUsesTargetFrame() {
  cutpoly::Engine engine;
  const cutpoly::Request request = scenarioB();

  // (2,2) is strictly inside both target-frame layers (the mapped clip triangle
  // spans x in [0, 5/2] at y=2), so the exact query agrees with the overlay.
  const auto interior = engine.inspect(
      request, cutpoly::RationalPoint{cutpoly::Rational(2), cutpoly::Rational(2)});
  check(interior.subject_inside && interior.clip_inside &&
            interior.result_inside,
        "target interior point (2,2) is inside both layers and intersection");
  check(!interior.on_subject_boundary && !interior.on_clip_boundary,
        "interior target point is not on either boundary");

  // (4,5) is the target-frame image of clip vertex Q=(6,8): the boundary flag
  // is the exact witness-style signal for a query landing on a projected vertex.
  const auto at_q = engine.inspect(
      request, cutpoly::RationalPoint{cutpoly::Rational(4), cutpoly::Rational(5)});
  check(at_q.on_clip_boundary && !at_q.on_subject_boundary,
        "target point (4,5) is a projected clip vertex only");

  // A proper crossing witness is detected on both layers by point queries too.
  const auto at_crossing = engine.inspect(
      request, cutpoly::RationalPoint{cutpoly::Rational(0), cutpoly::Rational(2)});
  check(at_crossing.on_subject_boundary && at_crossing.on_clip_boundary,
        "target crossing (0,2) is on both boundaries for inspect too");

  // The same numeric pair as the SOURCE vertex Q=(6,8) is not a clip point
  // in the target frame: queries are interpreted in target coordinates.
  const auto source_coords = engine.inspect(
      request,
      cutpoly::RationalPoint{cutpoly::Rational(6), cutpoly::Rational(8)});
  check(source_coords.subject_inside && !source_coords.clip_inside,
        "source-frame coordinates are not silently treated as target coords");
  check(!source_coords.on_clip_boundary,
        "untransformed source vertex coordinates do not hit projected boundary");

  // The legacy long-double entry point speaks the same target frame.
  const auto floating = engine.inspect(request, 2.0L, 2.0L);
  check(floating.subject_inside && floating.clip_inside &&
            !floating.on_clip_boundary,
        "long-double inspect uses the projected target frame");
}

void jsonSchemaVariantsAndRoundtrip() {
  cutpoly::Engine engine;
  const cutpoly::Request canonical = scenarioB();
  const std::string roundtrip_json = cutpoly::requestToJson(canonical, false);
  const cutpoly::Request reparsed = cutpoly::requestFromJson(roundtrip_json);
  const cutpoly::Result direct = engine.overlay(canonical);
  const cutpoly::Result replayed = engine.overlay(reparsed);
  check(replayed.digest == direct.digest,
        "projection survives request JSON roundtrip and replays identically");
  check(reparsed.projection.has_value() &&
            reparsed.projection->scale.str() == "1/2" &&
            reparsed.projection->source == cutpoly::ProjectionLayer::Clip,
        "canonical request JSON reparses the projection");

  // Tolerant alias schema: top-level "transform", "source", scale as a
  // {num,den} object and translation as an [x,y] array.
  const std::string alias_json = R"({
    "operation":"intersection",
    "subject":{"fill_rule":"even_odd","rings":[[[0,0],[9,0],[9,9],[0,9]]]},
    "clip":{"fill_rule":"even_odd","rings":[[[0,0],[3,0],[0,3]]]},
    "transform":{"source":"clip","scale":{"num":2,"den":3},"offset":[1,2]}
  })";
  const cutpoly::Request alias = cutpoly::requestFromJson(alias_json);
  check(alias.projection.has_value() &&
            alias.projection->source == cutpoly::ProjectionLayer::Clip &&
            alias.projection->scale.str() == "2/3" &&
            alias.projection->translate_x.str() == "1" &&
            alias.projection->translate_y.str() == "2",
        "alias projection schema parses to the exact same transform");
  const cutpoly::Result alias_result = engine.overlay(alias);
  check(alias_result.rings.size() == 1 &&
            alias_result.rings[0].signed_double_area.str() == "4",
        "alias schema projection yields exact area 2 (double area 4)");
  check(engine.verify(alias, alias_result, 24).ok, "alias projection verifies");

  // Projection nested inside the layer object names that layer as the source.
  const std::string nested_json = R"({
    "operation":"intersection",
    "subject":{"fill_rule":"even_odd","rings":[[[0,0],[10,0],[10,10],[0,10]]]},
    "clip":{"fill_rule":"even_odd","rings":[[[0,0],[1,0],[1,1],[0,1]]],
            "projection":{"scale":"2","translate":[0,0]}}
  })";
  const cutpoly::Request nested = cutpoly::requestFromJson(nested_json);
  check(nested.projection.has_value() &&
            nested.projection->source == cutpoly::ProjectionLayer::Clip &&
            nested.projection->scale.str() == "2",
        "layer-nested projection is bound to that layer");
  const cutpoly::Result nested_result = engine.overlay(nested);
  check(nested_result.rings.size() == 1 &&
            nested_result.rings[0].signed_double_area.str() == "8",
        "nested projection scales unit square to area 4");
}

void rationalTranslationAndNegativeScale() {
  cutpoly::Engine engine;
  // Rational translation only: clip unit square shifted by (1/2, 2/3),
  // staying fully inside the target [0,10]^2 frame.
  cutpoly::Request shifted{
      integerLayer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
      integerLayer({{{0, 0}, {2, 0}, {2, 2}, {0, 2}}}),
      cutpoly::Operation::Intersection};
  shifted.projection = cutpoly::Projection{
      cutpoly::ProjectionLayer::Clip, cutpoly::Rational(1),
      cutpoly::Rational(cutpoly::BigInt(1), cutpoly::BigInt(2)),
      cutpoly::Rational(cutpoly::BigInt(2), cutpoly::BigInt(3))};
  const cutpoly::Result shifted_result = engine.overlay(shifted);
  check(shifted_result.rings.size() == 1, "rational translation overlays");
  check(hasRingPoint(shifted_result, "1/2", "2/3"),
        "rational translation vertex is exact");
  check(engine.verify(shifted, shifted_result, 24).ok,
        "rational translation verifies");

  // Negative rational scale is a reflection plus scaling; the exact kernel
  // still produces a valid, verifiable overlay (only zero is rejected).
  cutpoly::Request reflected{
      integerLayer({{{0, 0}, {10, 0}, {10, 10}, {0, 10}}}),
      integerLayer({{{0, 0}, {2, 0}, {2, 2}, {0, 2}}}),
      cutpoly::Operation::Intersection};
  reflected.projection = cutpoly::Projection{
      cutpoly::ProjectionLayer::Clip,
      cutpoly::Rational(cutpoly::BigInt(-3), cutpoly::BigInt(2)),
      cutpoly::Rational(9), cutpoly::Rational(9)};
  // p' = -3/2 p + (9,9): square [0,2]^2 maps to x,y in [6,9], inside target.
  const cutpoly::Result reflected_result = engine.overlay(reflected);
  check(reflected_result.rings.size() == 1, "negative scale still overlays");
  check(reflected_result.rings.size() == 1 &&
            reflected_result.rings[0].signed_double_area.sign() > 0,
        "reflected intersection ring keeps canonical positive shell area");
  check(engine.verify(reflected, reflected_result, 24).ok,
        "negative scale result verifies");
}

}  // namespace

int main() {
  rationalTextParsing();
  projectionExactCrossings();
  nearMissMustNotBecomeContact();
  zeroScaleRejectsRequest();
  noProjectionKeepsBaselineCoordinates();
  inspectUsesTargetFrame();
  jsonSchemaVariantsAndRoundtrip();
  rationalTranslationAndNegativeScale();
  if (failures != 0) {
    std::cerr << failures << " projection test assertions failed\n";
    return 1;
  }
  std::cout << "all cutpoly projection assertions passed\n";
  return 0;
}

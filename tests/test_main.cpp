#include "cutpoly/engine.hpp"

#include <cmath>
#include <cstdlib>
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

void resultRecovery() {
  cutpoly::Engine engine;
  cutpoly::Request request{
      layer({{{0, 0}, {12, 0}, {12, 12}, {0, 12}}}, cutpoly::FillRule::NonZero),
      layer({{{3, 3}, {9, 3}, {9, 9}, {3, 9}}}),
      cutpoly::Operation::Difference};
  const auto result = engine.overlay(request);
  const std::string json = cutpoly::resultToJson(result, false);

  const auto recovered = cutpoly::resultFromJson(json);
  check(recovered.operation == result.operation, "reopen keeps operation");
  check(recovered.subject_fill == result.subject_fill, "reopen keeps subject fill");
  check(recovered.clip_fill == result.clip_fill, "reopen keeps clip fill");
  check(recovered.rings.size() == result.rings.size(), "reopen keeps ring count");
  check(cutpoly::resultToJson(recovered, false) == json,
        "re-encoding a reopened snapshot is byte-identical");
  check(cutpoly::canonicalResultDigest(recovered) == result.digest,
        "recomputed canonical digest is unchanged after reopen");

  const auto reject = [](const std::string& text, const std::string& message) {
    bool rejected = false;
    try {
      (void)cutpoly::resultFromJson(text);
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    check(rejected, message);
  };

  // Exact fractions are the only source of truth; decimals never recover data.
  reject(R"({"version":3})", "wrong snapshot version is rejected");
  reject(R"({"version":2,"operation":"frobnicate","subject_fill":"even_odd","clip_fill":"even_odd","digest":"x","receipts":[],"statistics":{},"rings":[],"contacts":[]})",
         "unknown operation is rejected");
  reject(R"({"version":2,"operation":"union","subject_fill":"even_odd","clip_fill":"even_odd","digest":"x","receipts":["parsed"],"statistics":{},"rings":[],"contacts":[]})",
         "truncated receipt chain is rejected");

  const std::string good_ring =
      R"({"hole":false,"parent":null,"signed_double_area":"6","points":[)"
      R"({"decimal":[0,0],"exact":["0","0"]},)"
      R"({"decimal":[3,0],"exact":["3","0"]},)"
      R"({"decimal":[0,2],"exact":["0","2"]}]})";
  const std::string good =
      R"({"version":2,"operation":"union","subject_fill":"even_odd","clip_fill":"even_odd",)"
      R"("digest":"D","receipts":["parsed","noded","selected","normalized"],)"
      R"("statistics":{"input_rings":1,"input_segments":3,"candidate_pairs":0,)"
      R"("exact_intersections":0,"atomic_edges":3,"selected_edges":3,"output_rings":1},)"
      R"("rings":[)" + good_ring +
      R"(],"contacts":[]})";
  reject(good, "mismatched digest is rejected");

  auto with_ring = [&](std::string ring_json) {
    return R"({"version":2,"operation":"union","subject_fill":"even_odd","clip_fill":"even_odd",)"
           R"("digest":"D","receipts":["parsed","noded","selected","normalized"],)"
           R"("statistics":{"input_rings":1,"input_segments":3,"candidate_pairs":0,)"
           R"("exact_intersections":0,"atomic_edges":3,"selected_edges":3,"output_rings":1},)"
           R"("rings":[)" + ring_json + R"(],"contacts":[]})";
  };

  reject(with_ring(R"({"hole":false,"parent":null,"signed_double_area":"6","points":[)"
                   R"({"decimal":[0,0],"exact":["1.5","0"]},)"
                   R"({"decimal":[3,0],"exact":["3","0"]},)"
                   R"({"decimal":[0,2],"exact":["0","2"]}]})"),
         "decimal-shaped fraction is rejected");
  reject(with_ring(R"({"hole":false,"parent":null,"signed_double_area":"6","points":[)"
                   R"({"decimal":[0,0],"exact":["2/4","0"]},)"
                   R"({"decimal":[3,0],"exact":["3","0"]},)"
                   R"({"decimal":[0,2],"exact":["0","2"]}]})"),
         "unreduced fraction is rejected");
  reject(with_ring(R"({"hole":false,"parent":null,"signed_double_area":"6","points":[)"
                   R"({"decimal":[0,0],"exact":["1/0","0"]},)"
                   R"({"decimal":[3,0],"exact":["3","0"]},)"
                   R"({"decimal":[0,2],"exact":["0","2"]}]})"),
         "zero denominator fraction is rejected");
  reject(with_ring(R"({"hole":true,"parent":null,"signed_double_area":"6","points":[)"
                   R"({"decimal":[0,0],"exact":["0","0"]},)"
                   R"({"decimal":[3,0],"exact":["3","0"]},)"
                   R"({"decimal":[0,2],"exact":["0","2"]}]})"),
         "hole without a parent is rejected");
  reject(with_ring(R"({"hole":false,"parent":9,"signed_double_area":"6","points":[)"
                   R"({"decimal":[0,0],"exact":["0","0"]},)"
                   R"({"decimal":[3,0],"exact":["3","0"]},)"
                   R"({"decimal":[0,2],"exact":["0","2"]}]})"),
         "shell carrying a parent is rejected");
  reject(with_ring(R"({"hole":false,"parent":null,"signed_double_area":"7","points":[)"
                   R"({"decimal":[0,0],"exact":["0","0"]},)"
                   R"({"decimal":[3,0],"exact":["3","0"]},)"
                   R"({"decimal":[0,2],"exact":["0","2"]}]})"),
         "stored area disagreeing with exact points is rejected");

  // Tampered decimals must not affect recovery: geometry comes from exact only.
  std::string lied_decimal = cutpoly::resultToJson(result, false);
  const auto decimal_pos = lied_decimal.find("\"decimal\":[");
  check(decimal_pos != std::string::npos, "serialized ring carries a decimal pair");
  const auto bracket_end = lied_decimal.find(']', decimal_pos);
  lied_decimal.replace(decimal_pos, bracket_end - decimal_pos + 1,
                       "\"decimal\":[999.25,-888.5]");
  const auto ignoring_decimal = cutpoly::resultFromJson(lied_decimal);
  bool rings_match = ignoring_decimal.rings.size() == result.rings.size();
  for (std::size_t i = 0; rings_match && i < result.rings.size(); ++i) {
    const auto& a = ignoring_decimal.rings[i];
    const auto& b = result.rings[i];
    rings_match = a.hole == b.hole && a.parent == b.parent &&
                  a.signed_double_area == b.signed_double_area &&
                  a.points == b.points;
  }
  check(rings_match,
        "lying decimals are ignored; exact fractions still rebuild the rings");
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
  resultRecovery();
  if (failures != 0) {
    std::cerr << failures << " test assertions failed\n";
    return 1;
  }
  std::cout << "all cutpoly native assertions passed\n";
  return 0;
}

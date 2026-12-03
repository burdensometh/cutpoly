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
  return cutpoly::Layer::single(std::vector<cutpoly::IntRing>(rings), fill);
}

cutpoly::Layer blocks(std::initializer_list<cutpoly::Block> items) {
  return cutpoly::Layer{std::vector<cutpoly::Block>(items)};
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

cutpoly::Layer holeCoveredBySibling() {
  // Block 0: 12x12 square with a 4x4 central hole (even-odd, two rings).
  // Block 1: 4x4 square exactly filling that hole (even-odd, one ring).
  return blocks({
      cutpoly::Block{{
                         {{0, 0}, {12, 0}, {12, 12}, {0, 12}},
                         {{4, 4}, {8, 4}, {8, 8}, {4, 8}},
                     },
                     cutpoly::FillRule::EvenOdd},
      cutpoly::Block{{
                         {{4, 4}, {8, 4}, {8, 8}, {4, 8}},
                     },
                     cutpoly::FillRule::EvenOdd},
  });
}

void multiBlockUnionCoverage() {
  cutpoly::Engine engine;
  cutpoly::Request request{holeCoveredBySibling(), layer({}),
                           cutpoly::Operation::Union};
  const auto result = engine.overlay(request);
  check(std::fabs(area(result) - 144.0L) < 1e-12L,
        "hole covered by a sibling block is not subtracted from the layer");
  check(result.rings.size() == 1, "covered hole leaves a single shell");
  check(engine.verify(request, result, 24).ok, "multi-block union verifies");

  const cutpoly::Request single_block{
      layer({{{0, 0}, {12, 0}, {12, 12}, {0, 12}},
             {{4, 4}, {8, 4}, {8, 8}, {4, 8}}}),
      layer({}), cutpoly::Operation::Union};
  const auto single_result = engine.overlay(single_block);
  check(std::fabs(area(single_result) - 128.0L) < 1e-12L,
        "same rings in one block still subtract the hole");
}

void multiBlockBoolean() {
  cutpoly::Engine engine;
  cutpoly::Request request{
      holeCoveredBySibling(),
      layer({{{6, -6}, {18, -6}, {18, 18}, {6, 18}}}),
      cutpoly::Operation::Intersection};
  const auto result = engine.overlay(request);
  check(std::fabs(area(result) - 72.0L) < 1e-12L,
        "boolean op uses the union coverage of a multi-block layer");
  check(engine.verify(request, result, 24).ok, "multi-block intersection verifies");
}

void mixedBlockRules() {
  cutpoly::Engine engine;
  // Each ring winds twice around its square: non_zero keeps it covered
  // (winding 2) while even_odd cancels it (parity 0).
  const cutpoly::IntRing wound{
      {0, 0}, {10, 0}, {10, 10}, {0, 10}, {0, 0}, {10, 0}, {10, 10}, {0, 10}};
  const cutpoly::IntRing wound_far{
      {20, 0}, {30, 0}, {30, 10}, {20, 10}, {20, 0}, {30, 0}, {30, 10}, {20, 10}};
  cutpoly::Request request{
      blocks({
          cutpoly::Block{{wound}, cutpoly::FillRule::NonZero},
          cutpoly::Block{{wound_far}, cutpoly::FillRule::EvenOdd},
      }),
      layer({}), cutpoly::Operation::Union};
  const auto result = engine.overlay(request);
  check(std::fabs(area(result) - 100.0L) < 1e-12L,
        "each block applies its own fill rule");
  check(engine.verify(request, result, 24).ok, "mixed-rule union verifies");
  check(engine.inspect(request, 5, 5).subject_inside,
        "non_zero block keeps double-wound coverage");
  check(!engine.inspect(request, 25, 5).subject_inside,
        "even_odd block cancels double-wound coverage");
}

void inspectEdgeKinds() {
  cutpoly::Engine engine;
  const cutpoly::Request request{holeCoveredBySibling(), layer({}),
                                 cutpoly::Operation::Union};

  auto location = engine.inspect(request, 6, 4);
  check(!location.on_subject_boundary && location.on_subject_internal_edge,
        "edge covered by a sibling block is an internal edge");

  location = engine.inspect(request, 0, 6);
  check(location.on_subject_boundary && !location.on_subject_internal_edge,
        "outer edge of the union is a true boundary");

  location = engine.inspect(request, 6, 6);
  check(location.subject_inside && !location.on_subject_boundary &&
            !location.on_subject_internal_edge,
        "interior point sits on no edge");

  location = engine.inspect(request, 20, 20);
  check(!location.subject_inside && !location.on_subject_boundary &&
            !location.on_subject_internal_edge,
        "exterior point sits on no edge");

  const cutpoly::Request single_block{
      layer({{{0, 0}, {12, 0}, {12, 12}, {0, 12}},
             {{4, 4}, {8, 4}, {8, 8}, {4, 8}}}),
      layer({}), cutpoly::Operation::Union};
  location = engine.inspect(single_block, 6, 4);
  check(location.on_subject_boundary && !location.on_subject_internal_edge,
        "uncovered hole edge stays a true boundary in a single block");
}

void blockProtocol() {
  cutpoly::Engine engine;
  const cutpoly::IntRing wound{
      {0, 0}, {10, 0}, {10, 10}, {0, 10}, {0, 0}, {10, 0}, {10, 10}, {0, 10}};
  const cutpoly::Request request{
      blocks({
          cutpoly::Block{{wound}, cutpoly::FillRule::NonZero},
          cutpoly::Block{{{{20, 0}, {30, 0}, {30, 10}, {20, 10}}},
                         cutpoly::FillRule::EvenOdd},
      }),
      layer({}), cutpoly::Operation::Union};
  const auto result = engine.overlay(request);

  const std::string json = cutpoly::requestToJson(request, false);
  check(json.find("\"blocks\"") != std::string::npos,
        "multi-block layer serializes with a blocks array");
  const auto reparsed = cutpoly::requestFromJson(json);
  check(cutpoly::requestToJson(reparsed, false) == json,
        "blocks JSON roundtrips byte-identically");
  check(engine.overlay(reparsed).digest == result.digest,
        "mixed fill rules survive save and reopen");
  check(engine.overlay(cutpoly::requestFromJson(
            cutpoly::requestToJson(request, true)))
            .digest == result.digest,
        "pretty blocks JSON reopens with the same coverage");

  const auto empty_blocks = cutpoly::requestFromJson(
      R"({"operation":"union","subject":{"blocks":[]},"clip":{"fill_rule":"even_odd","rings":[]}})");
  check(engine.overlay(empty_blocks).rings.empty(),
        "empty blocks array is an empty layer");

  const std::string result_json = cutpoly::resultToJson(result, false);
  check(result_json.find("mixed(") != std::string::npos,
        "result summary marks mixed fill rules");
  check(result_json.find("subject_block_fills") != std::string::npos,
        "result lists per-block fill rules");

  const cutpoly::Request single_block{layer({{{0, 0}, {5, 0}, {5, 4}, {0, 4}}}),
                                      layer({}), cutpoly::Operation::Union};
  check(cutpoly::requestToJson(single_block, false).find("\"blocks\"") ==
            std::string::npos,
        "single-block layer keeps the legacy JSON shape");

  const std::string legacy_json =
      R"({"operation":"union","subject":{"fill_rule":"even_odd","rings":[[[0,0],[12,0],[12,12],[0,12]],[[4,4],[8,4],[8,8],[4,8]]]},"clip":{"fill_rule":"even_odd","rings":[]}})";
  const cutpoly::Request direct{
      layer({{{0, 0}, {12, 0}, {12, 12}, {0, 12}},
             {{4, 4}, {8, 4}, {8, 8}, {4, 8}}}),
      layer({}), cutpoly::Operation::Union};
  check(engine.overlay(cutpoly::requestFromJson(legacy_json)).digest ==
            engine.overlay(direct).digest,
        "legacy single-block JSON reopens with the original coverage");

  bool rejected = false;
  try {
    (void)cutpoly::requestFromJson(
        R"({"operation":"union","subject":{"fill_rule":"even_odd","rings":[],"blocks":[]},"clip":{"fill_rule":"even_odd","rings":[]}})");
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, "layer mixing blocks with fill_rule/rings is rejected");

  rejected = false;
  try {
    (void)cutpoly::writeLegacyV1(request);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, "v1 writer rejects multi-block layers");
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
  multiBlockUnionCoverage();
  multiBlockBoolean();
  mixedBlockRules();
  inspectEdgeKinds();
  blockProtocol();
  if (failures != 0) {
    std::cerr << failures << " test assertions failed\n";
    return 1;
  }
  std::cout << "all cutpoly native assertions passed\n";
  return 0;
}

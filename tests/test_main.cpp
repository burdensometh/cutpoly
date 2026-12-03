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
  check(!result.rings[0].id.empty() && result.rings[0].id != result.rings[1].id,
        "shell and hole carry distinct stable ids");
  check(cutpoly::findRingById(result, result.rings[0].id) ==
            std::optional<std::size_t>(0),
        "ring id resolves to its own index");

  // Moving only the shell change (keep the hole fixed) must leave the hole id
  // untouched while the shell id changes.
  cutpoly::Request moved = request;
  moved.subject.rings[0][2] = {14, 12};
  moved.subject.rings[0][3] = {0, 12};
  const auto moved_result = engine.overlay(moved);
  bool hole_id_preserved = false;
  bool shell_id_changed = false;
  for (const auto& ring : moved_result.rings) {
    if (ring.hole && ring.id == result.rings[1].id) hole_id_preserved = true;
    if (!ring.hole && ring.id != result.rings[0].id) shell_id_changed = true;
  }
  check(hole_id_preserved, "editing the shell keeps the untouched hole id");
  check(shell_id_changed, "editing the shell changes only the shell id");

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

void nestedHoleParents() {
  cutpoly::Engine engine;
  // One even-odd subject expresses a disc with a hole and a solid island
  // inside that hole: outer square, middle square (hole), inner square
  // (island). The hole's direct parent is the outer shell, not the island;
  // the island is a shell in its own right that encloses no hole.
  cutpoly::Request request{
      layer({{{0, 0}, {20, 0}, {20, 20}, {0, 20}},
             {{4, 4}, {16, 4}, {16, 16}, {4, 16}},
             {{7, 7}, {10, 7}, {10, 10}, {7, 10}}}),
      layer({}), cutpoly::Operation::Union};
  const auto result = engine.overlay(request);
  check(result.rings.size() == 3, "nested union yields shell, hole, island");
  bool hole_found = false;
  bool island_found = false;
  for (const auto& ring : result.rings) {
    if (!ring.hole && std::fabs(std::fabs(ring.signed_double_area.toLongDouble()) -
                               2.0L * 9.0L) < 1e-9L) {
      island_found = true;
    }
  }
  for (const auto& ring : result.rings) {
    if (!ring.hole) continue;
    hole_found = true;
    check(ring.parent.has_value(), "nested hole still has a parent");
    if (ring.parent.has_value()) {
      const auto& parent = result.rings[*ring.parent];
      check(!parent.hole, "hole parent is a shell");
      check(std::fabs(std::fabs(parent.signed_double_area.toLongDouble()) -
                      2.0L * 400.0L) < 1e-9L,
            "hole's direct parent is the outer shell, not the inner island");
      check(parent.id != ring.id, "hole and parent have distinct ids");
    }
  }
  check(hole_found, "nested configuration produces a hole");
  check(island_found, "nested configuration produces an inner island shell");
  check(engine.verify(request, result, 64).ok, "nested configuration verifies");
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
  check(a.rings.size() == 1 && a.rings[0].id == b.rings[0].id,
        "rotated equivalent input keeps the same ring id");

  // A new, far-away component must not disturb the existing component's id.
  cutpoly::Request distant = first;
  distant.subject.rings.push_back({{1000, 1000}, {1004, 1000}, {1004, 1004}, {1000, 1004}});
  const auto with_distant = engine.overlay(distant);
  bool original_preserved = false;
  for (const auto& ring : with_distant.rings) {
    if (ring.id == a.rings[0].id) original_preserved = true;
  }
  check(original_preserved, "adding a distant component keeps existing ring id");

  // Snapshot round-trip: ids survive re-opening and resolve to the same
  // exact geometry.
  const std::string snapshot = cutpoly::resultToJson(a, false);
  const auto reopened = cutpoly::resultFromJson(snapshot);
  check(reopened.rings.size() == a.rings.size(), "reopened snapshot keeps ring count");
  for (const auto& ring : a.rings) {
    const auto* recovered = cutpoly::ringById(reopened, ring.id);
    check(recovered != nullptr, "reopened snapshot resolves ring id");
    if (recovered != nullptr) {
      check(cutpoly::sameRingGeometry(recovered->points, ring.points),
            "reopened snapshot id yields the same geometry");
      check(recovered->hole == ring.hole, "reopened snapshot keeps hole flag");
    }
  }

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

}  // namespace

int main() {
  rectangles();
  rationalCrossing();
  holeAndTouch();
  nestedHoleParents();
  selfIntersectionAndFill();
  canonicalAndProtocol();
  largeIntegers();
  invalidInput();
  if (failures != 0) {
    std::cerr << failures << " test assertions failed\n";
    return 1;
  }
  std::cout << "all cutpoly native assertions passed\n";
  return 0;
}

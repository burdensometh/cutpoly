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

bool legacyRejected(const std::string& text) {
  try {
    (void)cutpoly::readLegacyV1(text);
  } catch (const std::invalid_argument&) {
    return true;
  }
  return false;
}

void legacyMigration() {
  const std::string text =
      "CUTPOLY-V1\n"
      "# retained v1 writer output\n"
      "operation intersection\n"
      "layer subject\n"
      "ring 9007199254740993 0 9007199254741003 0 9007199254741003 10 9007199254740993 10\n"
      "layer clip\n"
      "ring 9007199254740998 -5 9007199254741008 -5 9007199254741008 5 9007199254740998 5\n";
  const auto migrated = cutpoly::readLegacyV1(text);
  check(migrated.operation == cutpoly::Operation::Intersection, "v1 operation is preserved");
  check(migrated.subject.fill_rule == cutpoly::FillRule::EvenOdd,
        "v1 subject keeps even_odd semantics");
  check(migrated.clip.fill_rule == cutpoly::FillRule::EvenOdd,
        "v1 clip keeps even_odd semantics");
  check(migrated.subject.rings.size() == 1 && migrated.clip.rings.size() == 1,
        "v1 layers and rings are retained");
  check(migrated.subject.rings[0][0].x == 9007199254740993LL &&
            migrated.clip.rings[0][3].x == 9007199254740998LL &&
            migrated.clip.rings[0][0].y == -5,
        "integers beyond 2^53 survive migration exactly");

  const std::string canonical = cutpoly::requestToJson(migrated, false);
  check(canonical.find("9007199254740993") != std::string::npos &&
            canonical.find("9007199254740998") != std::string::npos,
        "canonical request emits full decimal integers, never scientific notation");
  check(canonical.find("\"fill_rule\":\"even_odd\"") != std::string::npos,
        "canonical request records even_odd fill rules");
  check(cutpoly::stableDigest(cutpoly::requestToJson(
                cutpoly::readLegacyV1(text), false)) ==
                cutpoly::stableDigest(canonical),
        "re-reading the same snapshot yields the same migration identity");
  check(cutpoly::stableDigest(canonical) == cutpoly::stableDigest(canonical),
        "digest of the canonical bytes is deterministic");

  cutpoly::Engine engine;
  const auto roundtrip = cutpoly::requestFromJson(canonical);
  check(engine.overlay(roundtrip).digest == engine.overlay(migrated).digest,
        "canonical JSON roundtrip preserves the engine result");

  check(legacyRejected(""), "empty v1 snapshot is rejected");
  check(legacyRejected("CUTPOLY-V2\noperation union\nlayer subject\nlayer clip\n"),
        "bad header line is rejected");
  check(legacyRejected(
            "CUTPOLY-V1\nlayer subject\nring 0 0 1 0 0 1\noperation union\nlayer clip\n"),
        "operation after a layer is rejected");
  check(legacyRejected(
            "CUTPOLY-V1\noperation union\nlayer clip\nring 0 0 1 0 0 1\nlayer subject\n"),
        "clip before subject is rejected");
  check(legacyRejected(
            "CUTPOLY-V1\nring 0 0 1 0 0 1\noperation union\nlayer subject\nlayer clip\n"),
        "ring before any layer is rejected");
  check(legacyRejected(
            "CUTPOLY-V1\noperation union\nlayer subject\nring 0 0 1 0\nlayer clip\n"),
        "ring with fewer than three vertices is rejected");
  check(legacyRejected(
            "CUTPOLY-V1\noperation union\nlayer subject\nring 0 0 1 0 x 1\nlayer clip\n"),
        "non-integer coordinate is rejected");
  check(legacyRejected(
            "CUTPOLY-V1\noperation union\nlayer subject\nring 9223372036854775808 0 1 0 0 1\nlayer clip\n"),
        "coordinate outside signed 64-bit range is rejected");
  check(legacyRejected(
            "CUTPOLY-V1\noperation union\noperation xor\nlayer subject\nlayer clip\n"),
        "duplicate operation is rejected");
  check(legacyRejected(
            "CUTPOLY-V1\noperation union\nlayer subject\nlayer subject\nlayer clip\n"),
        "duplicate subject layer is rejected");
  check(legacyRejected(
            "CUTPOLY-V1\noperation union\nlayer subject\nmystery\nlayer clip\n"),
        "unknown record is rejected");
  check(legacyRejected("CUTPOLY-V1\nlayer subject\nlayer clip\n"),
        "missing operation is rejected");
  check(legacyRejected("CUTPOLY-V1\noperation union\nlayer subject\n"),
        "missing clip layer is rejected");
  try {
    const auto crlf = cutpoly::readLegacyV1(
        "CUTPOLY-V1\r\noperation union\r\nlayer subject\r\nring 0 0 1 0 0 1\r\n"
        "layer clip\r\n");
    check(crlf.operation == cutpoly::Operation::Union &&
              crlf.subject.rings[0][2].x == 0,
          "CRLF line endings parse identically to LF");
  } catch (const std::invalid_argument&) {
    check(false, "CRLF line endings parse identically to LF");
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
  legacyMigration();
  if (failures != 0) {
    std::cerr << failures << " test assertions failed\n";
    return 1;
  }
  std::cout << "all cutpoly native assertions passed\n";
  return 0;
}

#include "cutpoly/engine.hpp"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
  if (!condition) {
    ++failures;
    std::cerr << "FAIL: " << message << "\n";
  }
}

void checkThrows(const std::string& kind, const std::string& message,
                 const auto& operation) {
  bool rejected = false;
  try {
    operation();
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  if (!rejected) {
    ++failures;
    std::cerr << "FAIL (" << kind << "): " << message << "\n";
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

cutpoly::Request checkpointRequest() {
  return {layer({{{0, 0}, {6, 0}, {6, 5}, {0, 5}}}),
          layer({{{3, -1}, {8, -1}, {8, 3}, {3, 3}}}, cutpoly::FillRule::NonZero),
          cutpoly::Operation::Intersection};
}

void checkpointRoundTrip() {
  cutpoly::Engine engine;
  const auto request = checkpointRequest();
  const auto reference = engine.overlay(request);

  for (const std::string phase : {"noded", "selected"}) {
    setenv("CUTPOLY_FAIL_AFTER", phase.c_str(), 1);
    cutpoly::StageSnapshot snapshot;
    bool interrupted = false;
    try {
      (void)engine.overlayWithCheckpoint(request, "/tmp/cutpoly-test-snapshot.cps");
    } catch (const std::runtime_error&) {
      interrupted = true;
    }
    unsetenv("CUTPOLY_FAIL_AFTER");
    check(interrupted, phase + " checkpoint run interrupts after materializing");

    snapshot = cutpoly::loadStageSnapshot("/tmp/cutpoly-test-snapshot.cps");
    check(snapshot.phase == phase, phase + " snapshot records its phase");
    check(snapshot.request_digest ==
              cutpoly::stableDigest(cutpoly::requestToJson(request, false)),
          phase + " snapshot carries the canonical request digest");
    check(!snapshot.nodes.empty() && !snapshot.atomic_edges.empty(),
          phase + " snapshot materializes exact nodes and atomic edges");

    const auto resumed = engine.resumeOverlay(snapshot, request);
    check(cutpoly::resultToJson(resumed, false) ==
              cutpoly::resultToJson(reference, false),
          phase + " resume is byte-identical to a one-shot run");
    check(resumed.digest == reference.digest,
          phase + " resume preserves the deterministic digest");
    check(engine.verify(request, resumed, 24).ok,
          phase + " resumed result independently verifies");
  }
}

void checkpointNodingProvenance() {
  cutpoly::Engine engine;
  const auto request = checkpointRequest();
  setenv("CUTPOLY_FAIL_AFTER", "noded", 1);
  try {
    (void)engine.overlayWithCheckpoint(request, "/tmp/cutpoly-test-prov.cps");
  } catch (const std::runtime_error&) {
  }
  unsetenv("CUTPOLY_FAIL_AFTER");
  const auto snapshot = cutpoly::loadStageSnapshot("/tmp/cutpoly-test-prov.cps");

  check(snapshot.sources.size() == 8, "all eight original source segments are stored");
  check(snapshot.statistics.atomic_edges == snapshot.atomic_edges.size(),
        "stored atomic edge count matches statistics");
  for (const auto& atom : snapshot.atomic_edges) {
    check(!atom.source_segments.empty(),
          "every atomic edge retains its original-edge provenance");
    check(atom.layer_mask == 1U || atom.layer_mask == 2U || atom.layer_mask == 3U,
          "layer mask only names subject, clip or both");
    for (const auto source_id : atom.source_segments) {
      check(source_id < snapshot.sources.size(),
            "provenance ids reference real source segments");
    }
  }
  check(snapshot.subject_fill == cutpoly::FillRule::EvenOdd &&
            snapshot.clip_fill == cutpoly::FillRule::NonZero,
        "both layer fill rules are committed in the receipt");

  // The encoded form is self-describing and round-trips verbatim.
  const std::string encoded = cutpoly::encodeStageSnapshot(snapshot);
  const auto decoded = cutpoly::decodeStageSnapshot(encoded);
  check(cutpoly::encodeStageSnapshot(decoded) == encoded,
        "snapshot encode/decode is a stable round trip");
  check(decoded.atomic_edges.size() == snapshot.atomic_edges.size(),
        "round trip preserves every atomic edge");
}

void checkpointRejection() {
  cutpoly::Engine engine;
  const auto request = checkpointRequest();
  setenv("CUTPOLY_FAIL_AFTER", "noded", 1);
  try {
    (void)engine.overlayWithCheckpoint(request, "/tmp/cutpoly-test-reject.cps");
  } catch (const std::runtime_error&) {
  }
  unsetenv("CUTPOLY_FAIL_AFTER");
  const auto snapshot = cutpoly::loadStageSnapshot("/tmp/cutpoly-test-reject.cps");

  // Reusing an old request receipt with a different current request is refused.
  cutpoly::Request other = request;
  other.operation = cutpoly::Operation::Union;
  checkThrows("stale request", "resume rejects a mismatched current request", [&] {
    (void)engine.resumeOverlay(snapshot, other);
  });

  // Corrupt payloads are refused even when their outer framing looks valid.
  auto corrupt = [&](const std::string& label,
                     const std::function<void(std::string&)>& mutate) {
    std::string text = cutpoly::encodeStageSnapshot(snapshot);
    mutate(text);
    checkThrows(label, label + " is rejected on load", [&] {
      (void)cutpoly::decodeStageSnapshot(text);
    });
  };
  corrupt("truncated receipt", [](std::string& text) {
    const auto pos = text.find_last_of('\n', text.size() - 2);
    text.erase(pos == std::string::npos ? 0 : pos);
  });
  corrupt("bad checksum", [](std::string& text) {
    text.replace(text.size() - 17, 16, "0000000000000000");
  });
  corrupt("tampered node", [](std::string& text) {
    const auto pos = text.find("\nNODE ");
    const std::size_t digit = pos + 6;
    text.replace(digit, 1, 1, text[digit] == '0' ? '1' : '0');
    // keep the stale checksum so checksum validation must fire
  });
  corrupt("missing phase", [](std::string& text) {
    const auto start = text.find("PHASE ");
    const auto end = text.find('\n', start);
    text.erase(start, end - start + 1);
  });
  corrupt("unknown record", [](std::string& text) {
    text += "BOGUS 1\n";
  });

  // Empty and non-magic buffers are refused.
  checkThrows("empty", "empty snapshot is rejected", [&] {
    (void)cutpoly::decodeStageSnapshot("");
  });
  checkThrows("magic", "foreign magic is rejected", [&] {
    (void)cutpoly::decodeStageSnapshot("CUTPOLY-V1\noperation union\n");
  });
}

void checkpointEmptyRequest() {
  cutpoly::Engine engine;
  const cutpoly::Request request{layer({}), layer({}), cutpoly::Operation::Union};
  const auto reference = engine.overlay(request);
  check(reference.statistics.atomic_edges == 0,
        "empty request produces a zero-edge one-shot result");

  for (const std::string phase : {"noded", "selected"}) {
    setenv("CUTPOLY_FAIL_AFTER", phase.c_str(), 1);
    bool interrupted = false;
    try {
      (void)engine.overlayWithCheckpoint(request, "/tmp/cutpoly-test-empty.cps");
    } catch (const std::runtime_error&) {
      interrupted = true;
    }
    unsetenv("CUTPOLY_FAIL_AFTER");
    check(interrupted, phase + " empty checkpoint still interrupts");

    const auto snapshot = cutpoly::loadStageSnapshot("/tmp/cutpoly-test-empty.cps");
    check(snapshot.atomic_edges.empty() && snapshot.nodes.empty(),
          phase + " empty receipt materializes zero nodes and edges");
    const auto resumed = engine.resumeOverlay(snapshot, request);
    check(cutpoly::resultToJson(resumed, false) ==
              cutpoly::resultToJson(reference, false),
          phase + " empty receipt resumes byte-identically");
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
  checkpointRoundTrip();
  checkpointNodingProvenance();
  checkpointRejection();
  checkpointEmptyRequest();
  if (failures != 0) {
    std::cerr << failures << " test assertions failed\n";
    return 1;
  }
  std::cout << "all cutpoly native assertions passed\n";
  return 0;
}

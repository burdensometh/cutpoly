#include "internal.hpp"

#include <cstdlib>
#include <stdexcept>

namespace cutpoly {
namespace {

void maybeInterrupt(const char* phase) {
  const char* requested = std::getenv("CUTPOLY_FAIL_AFTER");
  if (requested != nullptr && std::string(requested) == phase) {
    throw std::runtime_error(std::string("controlled interruption after ") + phase);
  }
}

std::string canonicalPayload(const Result& result) {
  std::string payload = toString(result.operation) + "|" +
                        toString(result.subject_fill) + "|" +
                        toString(result.clip_fill);
  for (const auto& ring : result.rings) {
    payload += ring.hole ? "|H:" : "|S:";
    payload += ring.parent.has_value() ? std::to_string(*ring.parent) : "-";
    for (const auto& point : ring.points) payload += ";" + pointKey(point);
  }
  return payload;
}

void seedResult(Result& result, const Request& request) {
  result.operation = request.operation;
  result.subject_fill = request.subject.fill_rule;
  result.clip_fill = request.clip.fill_rule;
  result.statistics.input_rings =
      request.subject.rings.size() + request.clip.rings.size();
}

void applyNoding(Result& result, const internal::NodingResult& noding) {
  result.statistics.input_segments = noding.sources.size();
  result.statistics.candidate_pairs = noding.candidate_pairs;
  result.statistics.exact_intersections = noding.exact_intersections;
  result.statistics.atomic_edges = noding.edges.size();
  result.contacts = noding.contacts;
}

void finalizeRings(Result& result, const internal::SelectionResult& selection) {
  auto raw_rings = internal::stitch(selection);
  result.rings = internal::normalize(std::move(raw_rings));
  result.statistics.output_rings = result.rings.size();
  result.receipts.push_back("normalized");
  result.digest = stableDigest(canonicalPayload(result));
}

}  // namespace

Result Engine::overlay(const Request& request) const {
  Result result;
  seedResult(result, request);
  result.receipts.push_back("parsed");
  maybeInterrupt("parsed");

  internal::NodingResult noding = internal::node(request);
  applyNoding(result, noding);
  result.receipts.push_back("noded");
  maybeInterrupt("noded");

  internal::SelectionResult selection = internal::selectBoundary(request, noding);
  result.statistics.selected_edges = selection.edges.size();
  result.receipts.push_back("selected");
  maybeInterrupt("selected");

  finalizeRings(result, selection);
  maybeInterrupt("normalized");
  return result;
}

Result Engine::overlayWithCheckpoint(const Request& request,
                                     const std::string& checkpoint_path) const {
  Result result;
  seedResult(result, request);
  result.receipts.push_back("parsed");
  maybeInterrupt("parsed");

  internal::NodingResult noding = internal::node(request);
  applyNoding(result, noding);
  result.receipts.push_back("noded");
  if (std::getenv("CUTPOLY_FAIL_AFTER") != nullptr &&
      std::string(std::getenv("CUTPOLY_FAIL_AFTER")) == "noded") {
    // Materialize the complete receipt before the interruption so a re-run can
    // resume without re-noding (and without silently changing atomic edges).
    saveStageSnapshot(checkpoint_path,
                      internal::buildNodedSnapshot(request, noding,
                                                   result.statistics,
                                                   result.receipts));
    maybeInterrupt("noded");
  }

  internal::SelectionResult selection = internal::selectBoundary(request, noding);
  result.statistics.selected_edges = selection.edges.size();
  result.receipts.push_back("selected");
  if (std::getenv("CUTPOLY_FAIL_AFTER") != nullptr &&
      std::string(std::getenv("CUTPOLY_FAIL_AFTER")) == "selected") {
    StageSnapshot noded_snapshot = internal::buildNodedSnapshot(
        request, noding, result.statistics,
        std::vector<std::string>{"parsed", "noded"});
    saveStageSnapshot(checkpoint_path,
                      internal::buildSelectedSnapshot(
                          std::move(noded_snapshot), selection, result.statistics,
                          result.receipts));
    maybeInterrupt("selected");
  }

  finalizeRings(result, selection);
  maybeInterrupt("normalized");
  return result;
}

Result Engine::resumeOverlay(const StageSnapshot& snapshot,
                             std::optional<Request> expected_request) const {
  // Reject stale receipts: the recovered request must equal the request the
  // caller wants to run, field for field.
  if (expected_request.has_value()) {
    if (requestToJson(*expected_request, false) != snapshot.request_json) {
      throw std::invalid_argument(
          "checkpoint request summary does not match the current request; "
          "refusing to reuse an old request receipt");
    }
  }
  const Request& request = snapshot.request;

  // Rebuild exact internal structures from the receipt rather than re-running
  // the noder. decodeStageSnapshot has already proven checksum, digest,
  // fill-rule agreement, count consistency and every cross-reference.
  internal::NodingResult noding = internal::rebuildNoding(snapshot);

  Result result;
  seedResult(result, request);
  result.statistics = snapshot.statistics;
  result.statistics.selected_edges = 0;
  result.statistics.output_rings = 0;
  result.contacts = noding.contacts;
  result.receipts = snapshot.receipts;

  internal::SelectionResult selection;
  if (snapshot.phase == "noded") {
    selection = internal::selectBoundary(request, noding);
    result.statistics.selected_edges = selection.edges.size();
    result.receipts.push_back("selected");
  } else {
    selection = internal::rebuildSelection(snapshot, noding);
    result.statistics.selected_edges = selection.edges.size();
  }

  finalizeRings(result, selection);
  return result;
}

PointLocation Engine::inspect(const Request& request, long double x,
                              long double y) const {
  PointLocation location;
  location.subject_inside =
      internal::pointInLayer(request.subject, x, y, &location.on_subject_boundary);
  location.clip_inside =
      internal::pointInLayer(request.clip, x, y, &location.on_clip_boundary);
  location.result_inside = internal::booleanValue(
      request.operation, location.subject_inside, location.clip_inside);
  return location;
}

VerificationReport Engine::verify(const Request& request, const Result& result,
                                  std::size_t grid_resolution) const {
  return internal::verifyResult(request, result, grid_resolution);
}

}  // namespace cutpoly

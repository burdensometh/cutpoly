#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace cutpoly::internal {
namespace {

bool classifyResultExact(const WorkingRequest& request,
                         const RationalPoint& point,
                         bool* on_boundary = nullptr) {
  bool subject_boundary = false;
  bool clip_boundary = false;
  const bool subject =
      pointInRationalLayerExact(request.subject, point, &subject_boundary);
  const bool clip =
      pointInRationalLayerExact(request.clip, point, &clip_boundary);
  if (on_boundary != nullptr) *on_boundary = subject_boundary || clip_boundary;
  return booleanValue(request.operation, subject, clip);
}

std::pair<bool, bool> sideValues(const WorkingRequest& request,
                                 const AtomicEdge& edge) {
  const Rational dx = edge.b.x - edge.a.x;
  const Rational dy = edge.b.y - edge.a.y;
  if (dx.isZero() && dy.isZero()) return {false, false};
  const Rational absolute_dx = dx.sign() < 0 ? -dx : dx;
  const Rational absolute_dy = dy.sign() < 0 ? -dy : dy;
  Rational divisor =
      (absolute_dx + absolute_dy + Rational(1)) * Rational(1 << 20);
  const RationalPoint midpoint{(edge.a.x + edge.b.x) / Rational(2),
                               (edge.a.y + edge.b.y) / Rational(2)};

  bool last_left = false;
  bool last_right = false;
  for (int attempt = 0; attempt < 16; ++attempt) {
    const RationalPoint left_point{midpoint.x - dy / divisor,
                                   midpoint.y + dx / divisor};
    const RationalPoint right_point{midpoint.x + dy / divisor,
                                    midpoint.y - dx / divisor};
    bool left_boundary = false;
    bool right_boundary = false;
    last_left = classifyResultExact(request, left_point, &left_boundary);
    last_right = classifyResultExact(request, right_point, &right_boundary);
    if (!left_boundary && !right_boundary) return {last_left, last_right};
    divisor = divisor * Rational(2);
  }
  return {last_left, last_right};
}

long double directionAngle(const RationalPoint& from, const RationalPoint& to) {
  return std::atan2(to.y.toLongDouble() - from.y.toLongDouble(),
                    to.x.toLongDouble() - from.x.toLongDouble());
}

long double clockwiseTurn(long double from, long double to) {
  constexpr long double kTau = 6.283185307179586476925286766559005768L;
  long double turn = from - to;
  while (turn < 0.0L) turn += kTau;
  while (turn >= kTau) turn -= kTau;
  return turn;
}

}  // namespace

SelectionResult selectBoundary(const WorkingRequest& request,
                               const NodingResult& noding) {
  SelectionResult result;
  for (std::size_t i = 0; i < noding.edges.size(); ++i) {
    const auto& atom = noding.edges[i];
    const auto [left, right] = sideValues(request, atom);
    if (left == right) continue;
    if (left) {
      result.edges.push_back({atom.a, atom.b, i});
    } else {
      result.edges.push_back({atom.b, atom.a, i});
    }
  }
  return result;
}

std::vector<std::vector<RationalPoint>> stitch(
    const SelectionResult& selection) {
  std::unordered_map<std::string, std::vector<std::size_t>> outgoing;
  for (std::size_t i = 0; i < selection.edges.size(); ++i) {
    outgoing[pointKey(selection.edges[i].a)].push_back(i);
  }

  std::vector<bool> used(selection.edges.size(), false);
  std::vector<std::vector<RationalPoint>> rings;
  for (std::size_t seed = 0; seed < selection.edges.size(); ++seed) {
    if (used[seed]) continue;
    std::vector<RationalPoint> ring;
    std::size_t current = seed;
    const RationalPoint start = selection.edges[seed].a;
    std::size_t guard = 0;
    while (true) {
      if (++guard > selection.edges.size() + 1) {
        throw std::runtime_error("boundary stitching exceeded edge count");
      }
      const auto& edge = selection.edges[current];
      if (used[current]) {
        throw std::runtime_error("boundary edge was claimed by more than one ring");
      }
      used[current] = true;
      ring.push_back(edge.a);
      if (edge.b == start) break;

      const auto found = outgoing.find(pointKey(edge.b));
      if (found == outgoing.end()) {
        throw std::runtime_error("selected boundary contains an open chain at " +
                                 pointKey(edge.b));
      }
      const long double reverse_angle = directionAngle(edge.b, edge.a);
      std::optional<std::size_t> next;
      long double best_turn = std::numeric_limits<long double>::infinity();
      for (const std::size_t candidate : found->second) {
        if (used[candidate]) continue;
        const auto& candidate_edge = selection.edges[candidate];
        const long double candidate_angle =
            directionAngle(candidate_edge.a, candidate_edge.b);
        const long double turn = clockwiseTurn(reverse_angle, candidate_angle);
        if (turn < best_turn) {
          best_turn = turn;
          next = candidate;
        }
      }
      if (!next.has_value()) {
        throw std::runtime_error("no unused continuation for selected boundary at " +
                                 pointKey(edge.b));
      }
      current = *next;
    }
    if (ring.size() >= 3) rings.push_back(std::move(ring));
  }
  return rings;
}

}  // namespace cutpoly::internal

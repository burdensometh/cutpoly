#pragma once

#include "cutpoly/rational.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cutpoly {

struct IntPoint {
  std::int64_t x{};
  std::int64_t y{};
  friend bool operator==(const IntPoint&, const IntPoint&) = default;
};

using IntRing = std::vector<IntPoint>;

enum class FillRule { EvenOdd, NonZero, Positive, Negative };
enum class Operation { Union, Intersection, Difference, Xor };
enum class ContactKind { ProperCrossing, EndpointTouch, TJunction, CollinearOverlap };

struct Layer {
  std::vector<IntRing> rings;
  FillRule fill_rule{FillRule::EvenOdd};
};

struct Request {
  Layer subject;
  Layer clip;
  Operation operation{Operation::Intersection};
};

struct Contact {
  ContactKind kind{ContactKind::EndpointTouch};
  RationalPoint point;
  std::optional<RationalPoint> overlap_end;
  std::size_t first_segment{};
  std::size_t second_segment{};
};

// Identity of one original input edge, resolved back to the request layers.
// Indices are 0-based: layer 0 is "subject", layer 1 is "clip"; ring indexes
// the layer's ring array and edge indexes the ring segment from ring[edge] to
// ring[(edge + 1) % ring.size()]. The integer endpoints are the verbatim
// request coordinates, so a witness stays interpretable after reordering.
struct SourceEdgeRef {
  std::size_t layer{};
  std::size_t ring{};
  std::size_t edge{};
  IntPoint a;
  IntPoint b;
  // Exact parameter with contact_point == a + contact_t * (b - a).
  Rational contact_t;
  bool contact_at_a{false};   // contact point is the edge's first endpoint
  bool contact_at_b{false};   // contact point is the edge's second endpoint
  bool contact_interior{false};  // 0 < contact_t < 1: the edge is struck
  // True when at least one noded atomic piece of this source edge incident at
  // the contact was selected into the overlay boundary.
  bool survives_at_contact{false};
};

// A reference to an edge of a normalized output ring. The contact point does
// not have to be a ring vertex: ordinary collinear normalization may have
// removed it from ring.points while the edge still spans across it.
struct ResultEdgeRef {
  std::size_t ring{};
  std::size_t edge{};
};

// A complete, order-independent witness for one T-shaped contact: one original
// edge is hit at an interior point (hit) and another original edge terminates
// at the same exact point (terminating). Visibility is evaluated against the
// final normalized rings with exact predicates, so the distinction survives
// collinear point removal and survives persistence in the result snapshot.
struct TContactWitness {
  std::string key;
  RationalPoint point;
  SourceEdgeRef hit_edge;
  SourceEdgeRef terminating_edge;
  // True iff the exact contact point lies on an edge of a visible output ring.
  bool on_result_edge{false};
  std::optional<ResultEdgeRef> result_edge;
};

struct OutputRing {
  std::vector<RationalPoint> points;
  bool hole{false};
  std::optional<std::size_t> parent;
  Rational signed_double_area;
};

struct Statistics {
  std::size_t input_rings{};
  std::size_t input_segments{};
  std::size_t candidate_pairs{};
  std::size_t exact_intersections{};
  std::size_t atomic_edges{};
  std::size_t selected_edges{};
  std::size_t output_rings{};
};

struct Result {
  Operation operation{Operation::Intersection};
  FillRule subject_fill{FillRule::EvenOdd};
  FillRule clip_fill{FillRule::EvenOdd};
  std::vector<OutputRing> rings;
  std::vector<Contact> contacts;
  // Canonically ordered T-junction witnesses with resolved original edges and
  // exact visibility against the normalized rings.
  std::vector<TContactWitness> t_witnesses;
  std::vector<std::string> receipts;
  Statistics statistics;
  std::string digest;
};

[[nodiscard]] std::string toString(FillRule rule);
[[nodiscard]] std::string toString(Operation operation);
[[nodiscard]] std::string toString(ContactKind kind);
[[nodiscard]] FillRule parseFillRule(const std::string& text);
[[nodiscard]] Operation parseOperation(const std::string& text);
[[nodiscard]] ContactKind parseContactKind(const std::string& text);

}  // namespace cutpoly

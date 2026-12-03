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

// Names the layer whose native coordinates are transformed by a projection.
// The other layer's coordinate system is the shared target frame of the overlay.
enum class ProjectionLayer { Subject, Clip };

// Exact rational affine map from the source layer's native coordinates into the
// target (unprojected) layer's coordinate system:
//   target = scale * source + translate
// All components are canonical exact rationals; geometry never sees floats.
struct Projection {
  ProjectionLayer source{ProjectionLayer::Clip};
  Rational scale{1};
  Rational translate_x{0};
  Rational translate_y{0};

  [[nodiscard]] RationalPoint mapPoint(const RationalPoint& point) const {
    return {scale * point.x + translate_x, scale * point.y + translate_y};
  }

  [[nodiscard]] bool isIdentity() const {
    return scale.isInteger() && scale.numerator() == 1 &&
           translate_x.isZero() && translate_y.isZero();
  }
};

struct Layer {
  std::vector<IntRing> rings;
  FillRule fill_rule{FillRule::EvenOdd};
};

struct Request {
  Layer subject;
  Layer clip;
  Operation operation{Operation::Intersection};
  // Absent means both layers are already in one shared coordinate system and
  // the engine uses the raw integer coordinates exactly as in the baseline.
  std::optional<Projection> projection;
};

struct Contact {
  ContactKind kind{ContactKind::EndpointTouch};
  RationalPoint point;
  std::optional<RationalPoint> overlap_end;
  std::size_t first_segment{};
  std::size_t second_segment{};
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
  // The projection actually applied while producing these rings and contacts,
  // in target coordinates. Nullopt records that no projection was used.
  std::optional<Projection> projection;
  std::vector<OutputRing> rings;
  std::vector<Contact> contacts;
  std::vector<std::string> receipts;
  Statistics statistics;
  std::string digest;
};

[[nodiscard]] std::string toString(FillRule rule);
[[nodiscard]] std::string toString(Operation operation);
[[nodiscard]] std::string toString(ContactKind kind);
[[nodiscard]] std::string toString(ProjectionLayer layer);
[[nodiscard]] FillRule parseFillRule(const std::string& text);
[[nodiscard]] Operation parseOperation(const std::string& text);

}  // namespace cutpoly

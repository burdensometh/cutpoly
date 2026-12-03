#pragma once

#include "cutpoly/rational.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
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

// One independently imported region: its rings are classified by its own
// fill rule, producing the block's coverage.
struct Block {
  std::vector<IntRing> rings;
  FillRule fill_rule{FillRule::EvenOdd};
};

// A layer holds one or more independently imported blocks and covers the
// union of their coverages: a hole inside one block never subtracts area
// that another block already covers.
struct Layer {
  std::vector<Block> blocks;

  // Convenience for the classic single-region layer.
  [[nodiscard]] static Layer single(
      std::vector<IntRing> rings, FillRule fill_rule = FillRule::EvenOdd) {
    Layer layer;
    layer.blocks.push_back(Block{std::move(rings), fill_rule});
    return layer;
  }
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
  std::vector<FillRule> subject_block_fills;
  std::vector<FillRule> clip_block_fills;
  std::vector<OutputRing> rings;
  std::vector<Contact> contacts;
  std::vector<std::string> receipts;
  Statistics statistics;
  std::string digest;
};

[[nodiscard]] std::string toString(FillRule rule);
[[nodiscard]] std::string toString(Operation operation);
[[nodiscard]] std::string toString(ContactKind kind);
[[nodiscard]] FillRule parseFillRule(const std::string& text);
[[nodiscard]] Operation parseOperation(const std::string& text);

}  // namespace cutpoly

#include "internal.hpp"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

namespace cutpoly::internal {
namespace {

using u64 = std::uint64_t;
using u128 = __uint128_t;

constexpr std::size_t kExhaustiveThreshold = 32;
constexpr u64 kMaxGridAxis = 64;

u64 unsignedMagnitude(std::int64_t low, std::int64_t high) {
  // Both values fit in int64, so their difference fits in uint64 after
  // reinterpreting the endpoints as unsigned (well-defined unsigned wrap).
  const u64 uhigh = static_cast<u64>(high);
  const u64 ulow = static_cast<u64>(low);
  return uhigh - ulow;
}

u64 isqrtFloor(u64 value) {
  u64 guess = 1;
  if (value > 0) guess = static_cast<u64>(1) << ((64 - __builtin_clzll(value)) / 2);
  while (static_cast<u128>(guess) * guess > value) --guess;
  while (static_cast<u128>(guess + 1) * (guess + 1) <= value) ++guess;
  return guess;
}

u64 cellSize(u64 span, u64 grid) {
  // ceil(span / grid): keeps the grid axis count at or below `grid` even when
  // span is not evenly divisible.
  return span / grid + (span % grid == 0 ? 0U : 1U);
}

u64 cellIndex(std::int64_t coordinate, std::int64_t origin, u64 size) {
  const u64 offset = static_cast<u64>(coordinate) - static_cast<u64>(origin);
  return offset / size;
}

struct GridShape {
  std::int64_t origin_x{};
  std::int64_t origin_y{};
  u64 cell_width{1};
  u64 cell_height{1};
  u64 columns{1};
  u64 rows{1};
};

GridShape buildGridShape(const std::vector<SourceSegment>& segments) {
  std::int64_t min_x = segments.front().a.x;
  std::int64_t max_x = segments.front().a.x;
  std::int64_t min_y = segments.front().a.y;
  std::int64_t max_y = segments.front().a.y;
  for (const auto& segment : segments) {
    min_x = std::min({min_x, segment.a.x, segment.b.x});
    max_x = std::max({max_x, segment.a.x, segment.b.x});
    min_y = std::min({min_y, segment.a.y, segment.b.y});
    max_y = std::max({max_y, segment.a.y, segment.b.y});
  }

  GridShape shape;
  shape.origin_x = min_x;
  shape.origin_y = min_y;
  const u64 span_x = unsignedMagnitude(min_x, max_x);
  const u64 span_y = unsignedMagnitude(min_y, max_y);
  const u64 grid =
      std::min<u64>(kMaxGridAxis, std::max<u64>(1, isqrtFloor(segments.size())));
  shape.cell_width = cellSize(std::max<u64>(span_x, 1), grid);
  shape.cell_height = cellSize(std::max<u64>(span_y, 1), grid);
  shape.columns = span_x / shape.cell_width + 1;
  shape.rows = span_y / shape.cell_height + 1;
  return shape;
}

u128 cellKey(const GridShape& shape, u64 column, u64 row) {
  return static_cast<u128>(row) * static_cast<u128>(shape.columns) +
         static_cast<u128>(column);
}

struct PairHash {
  std::size_t operator()(u128 value) const noexcept {
    // SplitMix64-style mixing keeps the unordered set insensitive to segment
    // id clustering; the final output is sorted, so ordering stays deterministic.
    u64 low = static_cast<u64>(value);
    u64 high = static_cast<u64>(value >> 64);
    u64 mixed = low + 0x9e3779b97f4a7c15ULL + high * 0xbf58476d1ce4e5b9ULL;
    mixed = (mixed ^ (mixed >> 30)) * 0xbf58476d1ce4e5b9ULL;
    mixed = (mixed ^ (mixed >> 27)) * 0x94d049bb133111ebULL;
    return static_cast<std::size_t>(mixed ^ (mixed >> 31));
  }
};

}  // namespace

std::vector<CandidatePair> buildExhaustiveCandidatePairs(
    const std::vector<SourceSegment>& segments) {
  std::vector<CandidatePair> pairs;
  pairs.reserve(segments.size() * (segments.size() - 1) / 2);
  for (std::size_t i = 0; i < segments.size(); ++i) {
    for (std::size_t j = i + 1; j < segments.size(); ++j) {
      pairs.push_back({i, j});
    }
  }
  return pairs;
}

std::vector<CandidatePair> buildCandidatePairs(
    const std::vector<SourceSegment>& segments) {
  if (segments.size() < 2) return {};
  if (const char* mode = std::getenv("CUTPOLY_CANDIDATE_MODE");
      mode != nullptr && std::string(mode) == "brute") {
    return buildExhaustiveCandidatePairs(segments);
  }
  if (segments.size() <= kExhaustiveThreshold) {
    return buildExhaustiveCandidatePairs(segments);
  }

  const GridShape shape = buildGridShape(segments);
  // std::map gives a deterministic cell traversal regardless of hashing.
  std::map<u128, std::vector<std::size_t>> buckets;
  for (const auto& segment : segments) {
    const std::int64_t box_min_x = std::min(segment.a.x, segment.b.x);
    const std::int64_t box_max_x = std::max(segment.a.x, segment.b.x);
    const std::int64_t box_min_y = std::min(segment.a.y, segment.b.y);
    const std::int64_t box_max_y = std::max(segment.a.y, segment.b.y);
    const u64 first_column = cellIndex(box_min_x, shape.origin_x, shape.cell_width);
    const u64 last_column = cellIndex(box_max_x, shape.origin_x, shape.cell_width);
    const u64 first_row = cellIndex(box_min_y, shape.origin_y, shape.cell_height);
    const u64 last_row = cellIndex(box_max_y, shape.origin_y, shape.cell_height);
    for (u64 row = first_row; row <= last_row; ++row) {
      for (u64 column = first_column; column <= last_column; ++column) {
        buckets[cellKey(shape, column, row)].push_back(segment.id);
      }
    }
  }

  std::unordered_set<u128, PairHash> unique_pairs;
  for (const auto& [key, occupants] : buckets) {
    (void)key;
    for (std::size_t outer = 0; outer < occupants.size(); ++outer) {
      for (std::size_t inner = outer + 1; inner < occupants.size(); ++inner) {
        std::size_t first = occupants[outer];
        std::size_t second = occupants[inner];
        if (first > second) std::swap(first, second);
        unique_pairs.insert((static_cast<u128>(first) << 64) |
                            static_cast<u128>(second));
      }
    }
  }

  std::vector<CandidatePair> pairs;
  pairs.reserve(unique_pairs.size());
  for (const u128 encoded : unique_pairs) {
    pairs.push_back({static_cast<std::size_t>(encoded >> 64),
                     static_cast<std::size_t>(static_cast<u64>(encoded))});
  }
  std::sort(pairs.begin(), pairs.end(), [](const CandidatePair& lhs,
                                           const CandidatePair& rhs) {
    if (lhs.first != rhs.first) return lhs.first < rhs.first;
    return lhs.second < rhs.second;
  });
  return pairs;
}

}  // namespace cutpoly::internal

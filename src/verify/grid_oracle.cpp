#include "internal.hpp"

#include <algorithm>
#include <limits>

namespace cutpoly::internal {

std::size_t gridDisagreements(const Request& request, const Result& result,
                              std::size_t resolution, std::size_t* samples) {
  if (resolution < 2) resolution = 2;
  bool initialized = false;
  long double min_x = 0;
  long double max_x = 0;
  long double min_y = 0;
  long double max_y = 0;
  const auto include = [&](const Layer& layer, long double* out_min_x,
                           long double* out_max_x, long double* out_min_y,
                           long double* out_max_y, bool* out_initialized) {
    for (const auto& block : layer.blocks) {
      for (const auto& ring : block.rings) {
        for (const auto& point : ring) {
          const long double x = static_cast<long double>(point.x);
          const long double y = static_cast<long double>(point.y);
          if (!*out_initialized) {
            *out_min_x = *out_max_x = x;
            *out_min_y = *out_max_y = y;
            *out_initialized = true;
          } else {
            *out_min_x = std::min(*out_min_x, x);
            *out_max_x = std::max(*out_max_x, x);
            *out_min_y = std::min(*out_min_y, y);
            *out_max_y = std::max(*out_max_y, y);
          }
        }
      }
    }
  };
  include(request.subject, &min_x, &max_x, &min_y, &max_y, &initialized);
  include(request.clip, &min_x, &max_x, &min_y, &max_y, &initialized);
  if (!initialized || min_x == max_x || min_y == max_y) {
    if (samples != nullptr) *samples = 0;
    return 0;
  }

  const long double step_x = (max_x - min_x) / static_cast<long double>(resolution);
  const long double step_y = (max_y - min_y) / static_cast<long double>(resolution);
  std::size_t checked = 0;
  std::size_t disagreements = 0;
  for (std::size_t row = 0; row < resolution; ++row) {
    for (std::size_t column = 0; column < resolution; ++column) {
      const long double x = min_x + (static_cast<long double>(column) + 0.5L) * step_x;
      const long double y = min_y + (static_cast<long double>(row) + 0.5L) * step_y;
      bool subject_boundary = false;
      bool clip_boundary = false;
      bool result_boundary = false;
      const bool subject = pointInLayer(request.subject, x, y, &subject_boundary);
      const bool clip = pointInLayer(request.clip, x, y, &clip_boundary);
      const bool actual = pointInResult(result.rings, x, y, &result_boundary);
      if (subject_boundary || clip_boundary || result_boundary) continue;
      const bool expected = booleanValue(request.operation, subject, clip);
      ++checked;
      if (actual != expected) ++disagreements;
    }
  }
  if (samples != nullptr) *samples = checked;
  return disagreements;
}

}  // namespace cutpoly::internal

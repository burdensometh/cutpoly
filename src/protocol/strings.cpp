#include "cutpoly/engine.hpp"

namespace cutpoly {

std::string toString(FillRule rule) {
  switch (rule) {
    case FillRule::EvenOdd:
      return "even_odd";
    case FillRule::NonZero:
      return "non_zero";
    case FillRule::Positive:
      return "positive";
    case FillRule::Negative:
      return "negative";
  }
  return "unknown";
}

std::string toString(Operation operation) {
  switch (operation) {
    case Operation::Union:
      return "union";
    case Operation::Intersection:
      return "intersection";
    case Operation::Difference:
      return "difference";
    case Operation::Xor:
      return "xor";
  }
  return "unknown";
}

std::string toString(ContactKind kind) {
  switch (kind) {
    case ContactKind::ProperCrossing:
      return "proper_crossing";
    case ContactKind::EndpointTouch:
      return "endpoint_touch";
    case ContactKind::TJunction:
      return "t_junction";
    case ContactKind::CollinearOverlap:
      return "collinear_overlap";
  }
  return "unknown";
}

FillRule parseFillRule(const std::string& text) {
  if (text == "even_odd") return FillRule::EvenOdd;
  if (text == "non_zero") return FillRule::NonZero;
  if (text == "positive") return FillRule::Positive;
  if (text == "negative") return FillRule::Negative;
  throw std::invalid_argument("unsupported fill rule: " + text);
}

Operation parseOperation(const std::string& text) {
  if (text == "union") return Operation::Union;
  if (text == "intersection") return Operation::Intersection;
  if (text == "difference") return Operation::Difference;
  if (text == "xor") return Operation::Xor;
  throw std::invalid_argument("unsupported operation: " + text);
}

}  // namespace cutpoly

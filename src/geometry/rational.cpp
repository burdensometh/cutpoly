#include "cutpoly/rational.hpp"

#include <boost/multiprecision/cpp_dec_float.hpp>
#include <stdexcept>
#include <vector>

namespace cutpoly {
namespace {

BigInt absBig(BigInt value) { return value < 0 ? -value : value; }

BigInt gcdBig(BigInt a, BigInt b) {
  a = absBig(std::move(a));
  b = absBig(std::move(b));
  while (b != 0) {
    BigInt remainder = a % b;
    a = std::move(b);
    b = std::move(remainder);
  }
  return a;
}

}  // namespace

Rational::Rational() : numerator_(0), denominator_(1) {}

Rational::Rational(std::int64_t value) : numerator_(value), denominator_(1) {}

Rational::Rational(BigInt numerator, BigInt denominator)
    : numerator_(std::move(numerator)), denominator_(std::move(denominator)) {
  if (denominator_ == 0) {
    throw std::invalid_argument("rational denominator is zero");
  }
  normalize();
}

void Rational::normalize() {
  if (denominator_ < 0) {
    denominator_ = -denominator_;
    numerator_ = -numerator_;
  }
  if (numerator_ == 0) {
    denominator_ = 1;
    return;
  }
  const BigInt divisor = gcdBig(numerator_, denominator_);
  numerator_ /= divisor;
  denominator_ /= divisor;
}

int Rational::sign() const noexcept {
  if (numerator_ < 0) return -1;
  if (numerator_ > 0) return 1;
  return 0;
}

long double Rational::toLongDouble() const {
  using Decimal = boost::multiprecision::number<
      boost::multiprecision::cpp_dec_float<80>>;
  const Decimal n(numerator_.convert_to<std::string>());
  const Decimal d(denominator_.convert_to<std::string>());
  return (n / d).convert_to<long double>();
}

std::string Rational::str() const {
  const std::string n = numerator_.convert_to<std::string>();
  if (denominator_ == 1) return n;
  return n + "/" + denominator_.convert_to<std::string>();
}

Rational operator+(const Rational& lhs, const Rational& rhs) {
  return {lhs.numerator_ * rhs.denominator_ + rhs.numerator_ * lhs.denominator_,
          lhs.denominator_ * rhs.denominator_};
}

Rational operator-(const Rational& lhs, const Rational& rhs) {
  return {lhs.numerator_ * rhs.denominator_ - rhs.numerator_ * lhs.denominator_,
          lhs.denominator_ * rhs.denominator_};
}

Rational operator*(const Rational& lhs, const Rational& rhs) {
  return {lhs.numerator_ * rhs.numerator_, lhs.denominator_ * rhs.denominator_};
}

Rational operator/(const Rational& lhs, const Rational& rhs) {
  if (rhs.numerator_ == 0) throw std::domain_error("division by zero");
  return {lhs.numerator_ * rhs.denominator_, lhs.denominator_ * rhs.numerator_};
}

Rational operator-(const Rational& value) {
  return {-value.numerator_, value.denominator_};
}

std::strong_ordering operator<=>(const Rational& lhs, const Rational& rhs) {
  const BigInt left = lhs.numerator_ * rhs.denominator_;
  const BigInt right = rhs.numerator_ * lhs.denominator_;
  if (left < right) return std::strong_ordering::less;
  if (left > right) return std::strong_ordering::greater;
  return std::strong_ordering::equal;
}

std::string pointKey(const RationalPoint& point) {
  return point.x.str() + "," + point.y.str();
}

std::string ringIdentity(const std::vector<RationalPoint>& ring) {
  // The identity describes the *geometric* closed boundary: it ignores
  // where the ring starts and which direction it is wound. Every occurrence
  // of the numerically-least vertex is considered as a possible start (a
  // ring may revisit a vertex, e.g. a bowtie), and the lexicographically
  // least forward and reverse key sequences are compared. This is stable
  // across component ordering, input start points, and winding reversal, and
  // it changes only if the boundary itself changes.
  if (ring.empty()) return "ring[]";

  const std::size_t count = ring.size();
  std::size_t least = 0;
  for (std::size_t i = 1; i < count; ++i) {
    const RationalPoint& candidate = ring[i];
    const RationalPoint& current = ring[least];
    if (candidate.x != current.x) {
      if (candidate.x < current.x) least = i;
    } else if (candidate.y < current.y) {
      least = i;
    }
  }

  const auto rotations = [&](bool reverse) {
    std::vector<std::vector<std::string>> sequences;
    for (std::size_t start = 0; start < count; ++start) {
      const RationalPoint& anchor = ring[start];
      if (anchor != ring[least]) continue;
      std::vector<std::string> keys;
      keys.reserve(count);
      for (std::size_t offset = 0; offset < count; ++offset) {
        const std::size_t index =
            reverse ? (start + count - offset) % count : (start + offset) % count;
        keys.push_back(pointKey(ring[index]));
      }
      sequences.push_back(std::move(keys));
    }
    return sequences;
  };

  const auto least_of = [](const std::vector<std::vector<std::string>>& sequences) {
    std::vector<std::string> best = sequences.front();
    for (const auto& candidate : sequences) {
      if (std::lexicographical_compare(candidate.begin(), candidate.end(),
                                       best.begin(), best.end())) {
        best = candidate;
      }
    }
    return best;
  };

  const std::vector<std::string> forward = least_of(rotations(false));
  const std::vector<std::string> backward = least_of(rotations(true));
  const std::vector<std::string>& chosen =
      std::lexicographical_compare(backward.begin(), backward.end(),
                                   forward.begin(), forward.end())
          ? backward
          : forward;

  std::string payload = "ring[";
  for (std::size_t i = 0; i < chosen.size(); ++i) {
    if (i != 0) payload.push_back(';');
    payload += chosen[i];
  }
  payload.push_back(']');
  return payload;
}

bool sameRingGeometry(const std::vector<RationalPoint>& first,
                      const std::vector<RationalPoint>& second) {
  if (first.size() != second.size()) return false;
  if (first.empty()) return true;
  const std::size_t count = first.size();
  for (std::size_t start = 0; start < count; ++start) {
    if (second[start] != first[0]) continue;
    bool forward = true;
    bool backward = true;
    for (std::size_t offset = 0; offset < count; ++offset) {
      if (first[offset] != second[(start + offset) % count]) forward = false;
      if (first[offset] != second[(start + count - offset) % count]) backward = false;
      if (!forward && !backward) break;
    }
    if (forward || backward) return true;
  }
  return false;
}

Rational cross(const RationalPoint& a, const RationalPoint& b,
               const RationalPoint& c) {
  return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

Rational signedDoubleArea(const std::vector<RationalPoint>& ring) {
  Rational area;
  if (ring.size() < 3) return area;
  for (std::size_t i = 0; i < ring.size(); ++i) {
    const auto& a = ring[i];
    const auto& b = ring[(i + 1) % ring.size()];
    area = area + a.x * b.y - b.x * a.y;
  }
  return area;
}

bool ringContainsPoint(const std::vector<RationalPoint>& ring,
                       const RationalPoint& point) {
  // Exact even-odd ray cast to the right. Points strictly on an edge give an
  // unspecified answer; callers only probe points known to be off every edge
  // (for example a hole vertex, which never coincides with a shell edge).
  bool inside = false;
  for (std::size_t i = 0; i < ring.size(); ++i) {
    const auto& a = ring[i];
    const auto& b = ring[(i + 1) % ring.size()];
    if ((a.y > point.y) == (b.y > point.y)) continue;
    const Rational at_x = a.x + (point.y - a.y) * (b.x - a.x) / (b.y - a.y);
    if (at_x > point.x) inside = !inside;
  }
  return inside;
}

}  // namespace cutpoly

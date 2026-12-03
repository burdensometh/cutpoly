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
  // Fast path for integer coordinates: direct conversion avoids building an
  // 80-digit decimal from strings for every grid-sample edge evaluation.
  if (denominator_ == 1) {
    return numerator_.convert_to<long double>();
  }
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

}  // namespace cutpoly

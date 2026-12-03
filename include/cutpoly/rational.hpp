#pragma once

#include <boost/multiprecision/cpp_int.hpp>
#include <compare>
#include <cstdint>
#include <string>
#include <vector>

namespace cutpoly {

using BigInt = boost::multiprecision::cpp_int;

class Rational {
 public:
  Rational();
  Rational(std::int64_t value);  // NOLINT(google-explicit-constructor)
  Rational(BigInt numerator, BigInt denominator);

  [[nodiscard]] const BigInt& numerator() const noexcept { return numerator_; }
  [[nodiscard]] const BigInt& denominator() const noexcept { return denominator_; }
  [[nodiscard]] bool isInteger() const noexcept { return denominator_ == 1; }
  [[nodiscard]] bool isZero() const noexcept { return numerator_ == 0; }
  [[nodiscard]] int sign() const noexcept;
  [[nodiscard]] long double toLongDouble() const;
  [[nodiscard]] std::string str() const;

  // Parses an exact rational token: an integer ("-12"), a fraction ("3/2",
  // "-1/4"), or a decimal with optional exponent ("0.5", "1e-3"). No binary
  // floating point is involved; the token is converted to a canonical Rational.
  [[nodiscard]] static Rational parseText(const std::string& text);

  friend Rational operator+(const Rational& lhs, const Rational& rhs);
  friend Rational operator-(const Rational& lhs, const Rational& rhs);
  friend Rational operator*(const Rational& lhs, const Rational& rhs);
  friend Rational operator/(const Rational& lhs, const Rational& rhs);
  friend Rational operator-(const Rational& value);
  friend bool operator==(const Rational& lhs, const Rational& rhs) = default;
  friend std::strong_ordering operator<=>(const Rational& lhs, const Rational& rhs);

 private:
  void normalize();
  BigInt numerator_;
  BigInt denominator_;
};

struct RationalPoint {
  Rational x;
  Rational y;
  friend bool operator==(const RationalPoint&, const RationalPoint&) = default;
};

[[nodiscard]] std::string pointKey(const RationalPoint& point);
[[nodiscard]] Rational cross(const RationalPoint& a, const RationalPoint& b,
                             const RationalPoint& c);
[[nodiscard]] Rational signedDoubleArea(const std::vector<RationalPoint>& ring);

}  // namespace cutpoly

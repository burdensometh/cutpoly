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
[[nodiscard]] std::string ringIdentity(const std::vector<RationalPoint>& ring);
[[nodiscard]] bool sameRingGeometry(const std::vector<RationalPoint>& first,
                                    const std::vector<RationalPoint>& second);
[[nodiscard]] Rational cross(const RationalPoint& a, const RationalPoint& b,
                             const RationalPoint& c);
[[nodiscard]] Rational signedDoubleArea(const std::vector<RationalPoint>& ring);
[[nodiscard]] bool ringContainsPoint(const std::vector<RationalPoint>& ring,
                                     const RationalPoint& point);

}  // namespace cutpoly

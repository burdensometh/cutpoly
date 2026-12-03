#include "cutpoly/rational.hpp"

#include <boost/multiprecision/cpp_dec_float.hpp>

#include <cctype>
#include <climits>
#include <stdexcept>
#include <utility>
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

namespace {

// Parses a signed decimal integer token (no sign manipulation beyond one
// leading '-') into a BigInt by repeated multiply-add so leading zeros and
// values beyond int64 are handled exactly.
BigInt parseDecimalInteger(const std::string& text, std::size_t begin,
                           std::size_t end) {
  std::size_t position = begin;
  while (position < end &&
         std::isspace(static_cast<unsigned char>(text[position]))) {
    ++position;
  }
  bool negative = false;
  if (position < end && (text[position] == '-' || text[position] == '+')) {
    negative = text[position] == '-';
    ++position;
  }
  while (position < end &&
         std::isspace(static_cast<unsigned char>(text[position]))) {
    ++position;
  }
  if (position >= end || !std::isdigit(static_cast<unsigned char>(text[position]))) {
    throw std::invalid_argument("invalid rational number: " + text);
  }
  BigInt value = 0;
  for (; position < end; ++position) {
    if (!std::isdigit(static_cast<unsigned char>(text[position]))) {
      if (std::isspace(static_cast<unsigned char>(text[position]))) continue;
      throw std::invalid_argument("invalid rational number: " + text);
    }
    value *= 10;
    value += text[position] - '0';
  }
  return negative ? -value : value;
}

BigInt powerOfTen(std::size_t exponent) {
  BigInt value = 1;
  for (std::size_t i = 0; i < exponent; ++i) value *= 10;
  return value;
}

std::string trimCopy(const std::string& text) {
  std::size_t begin = 0;
  while (begin < text.size() &&
         std::isspace(static_cast<unsigned char>(text[begin]))) {
    ++begin;
  }
  std::size_t end = text.size();
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  return text.substr(begin, end - begin);
}

}  // namespace

Rational Rational::parseText(const std::string& raw) {
  const std::string text = trimCopy(raw);
  if (text.empty()) throw std::invalid_argument("empty rational number");

  const std::size_t slash = text.find('/');
  if (slash != std::string::npos) {
    if (text.find('/', slash + 1) != std::string::npos) {
      throw std::invalid_argument("invalid rational fraction: " + raw);
    }
    const BigInt numerator = parseDecimalInteger(text, 0, slash);
    const BigInt denominator = parseDecimalInteger(text, slash + 1, text.size());
    return Rational(numerator, denominator);  // rejects a zero denominator
  }

  // Decimal form with optional exponent, e.g. "1.5", "-0.25", "1e-3".
  std::size_t mantissa_end = text.size();
  int exponent = 0;
  const std::size_t exponent_pos = text.find_first_of("eE");
  if (exponent_pos != std::string::npos) {
    mantissa_end = exponent_pos;
    const std::string exponent_text = text.substr(exponent_pos + 1);
    if (exponent_text.empty()) {
      throw std::invalid_argument("invalid rational exponent: " + raw);
    }
    const BigInt parsed_exponent =
        parseDecimalInteger(exponent_text, 0, exponent_text.size());
    if (parsed_exponent < INT_MIN || parsed_exponent > INT_MAX) {
      throw std::invalid_argument("rational exponent out of range: " + raw);
    }
    exponent = parsed_exponent.convert_to<int>();
  }

  std::size_t integer_end = mantissa_end;
  std::size_t dot = text.find('.');
  if (dot != std::string::npos) {
    if (dot > mantissa_end || text.find('.', dot + 1) != std::string::npos) {
      throw std::invalid_argument("invalid decimal rational: " + raw);
    }
    integer_end = dot;
  }

  // Concatenate the integer and fractional digits into one exact numerator.
  BigInt numerator = 0;
  std::size_t fractional_digits = 0;
  bool negative = false;
  std::size_t index = 0;
  if (index < mantissa_end && (text[index] == '-' || text[index] == '+')) {
    negative = text[index] == '-';
    ++index;
  }
  bool saw_digit = false;
  for (; index < mantissa_end; ++index) {
    if (text[index] == '.') continue;
    if (!std::isdigit(static_cast<unsigned char>(text[index]))) {
      throw std::invalid_argument("invalid decimal rational: " + raw);
    }
    saw_digit = true;
    numerator *= 10;
    numerator += text[index] - '0';
    if (index > integer_end) ++fractional_digits;
  }
  if (!saw_digit) throw std::invalid_argument("invalid decimal rational: " + raw);
  if (negative) numerator = -numerator;

  BigInt denominator = powerOfTen(fractional_digits);
  if (exponent >= 0) {
    numerator *= powerOfTen(static_cast<std::size_t>(exponent));
  } else {
    denominator *= powerOfTen(static_cast<std::size_t>(-exponent));
  }
  return Rational(std::move(numerator), std::move(denominator));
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

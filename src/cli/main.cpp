#include "cutpoly/engine.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

std::string readFile(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("cannot open input: " + path);
  std::ostringstream bytes;
  bytes << input.rdbuf();
  return bytes.str();
}

void writeFile(const std::string& path, const std::string& bytes) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output) throw std::runtime_error("cannot open output: " + path);
  output << bytes;
  if (!output) throw std::runtime_error("failed to write output: " + path);
}

long double parseDecimal(const std::string& value) {
  std::size_t consumed = 0;
  const long double result = std::stold(value, &consumed);
  if (consumed != value.size()) throw std::invalid_argument("invalid decimal: " + value);
  return result;
}

// Exact coordinate parser for witness queries: accepts integers, finite
// decimals (4.0, -3.5) and explicit rationals (2/5) without floating point.
cutpoly::Rational parseExactCoordinate(const std::string& value) {
  auto parseBig = [](const std::string& text) {
    cutpoly::BigInt value_big;
    std::istringstream stream(text);
    stream >> value_big;
    if (!stream || !stream.eof()) {
      throw std::invalid_argument("invalid exact integer: " + text);
    }
    return value_big;
  };
  auto digitsOnly = [](const std::string& text) {
    if (text.empty()) return false;
    return text.find_first_not_of("0123456789") == std::string::npos;
  };
  const std::size_t slash = value.find('/');
  if (slash != std::string::npos) {
    const std::string numerator_text = value.substr(0, slash);
    const std::string denominator_text = value.substr(slash + 1);
    // Sign is accepted on either side by the BigInt stream parser; require a
    // numeric token so malformed input cannot silently become zero.
    auto signedDigits = [&](const std::string& text) {
      return !text.empty() &&
             (digitsOnly(text) ||
              ((text[0] == '-' || text[0] == '+') && digitsOnly(text.substr(1))));
    };
    if (!signedDigits(numerator_text) || !signedDigits(denominator_text)) {
      throw std::invalid_argument("invalid exact rational coordinate: " + value);
    }
    cutpoly::BigInt numerator = parseBig(numerator_text);
    cutpoly::BigInt denominator = parseBig(denominator_text);
    if (denominator == 0) throw std::invalid_argument("zero denominator in coordinate: " + value);
    return {std::move(numerator), std::move(denominator)};
  }
  std::string text = value;
  int sign = 1;
  if (!text.empty() && (text[0] == '-' || text[0] == '+')) {
    if (text[0] == '-') sign = -1;
    text.erase(text.begin());
  }
  const std::size_t dot = text.find('.');
  if (dot == std::string::npos) {
    if (!digitsOnly(text)) throw std::invalid_argument("invalid exact coordinate: " + value);
    cutpoly::BigInt numerator = parseBig(text);
    if (sign < 0) numerator = -numerator;
    return {std::move(numerator), cutpoly::BigInt(1)};
  }
  const std::string whole_part = text.substr(0, dot);
  const std::string fraction = text.substr(dot + 1);
  if (fraction.empty() || !digitsOnly(fraction) ||
      (!whole_part.empty() && !digitsOnly(whole_part)) ||
      (whole_part.empty() && fraction.empty())) {
    throw std::invalid_argument("invalid exact coordinate: " + value);
  }
  cutpoly::BigInt numerator(whole_part.empty() ? "0" : whole_part);
  for (char digit : fraction) {
    numerator *= 10;
    numerator += cutpoly::BigInt(digit - '0');
  }
  cutpoly::BigInt denominator = 1;
  for (std::size_t i = 0; i < fraction.size(); ++i) denominator *= 10;
  if (sign < 0) numerator = -numerator;
  return {std::move(numerator), std::move(denominator)};
}

cutpoly::RationalPoint parseExactPointPair(const std::string& x,
                                           const std::string& y) {
  return {parseExactCoordinate(x), parseExactCoordinate(y)};
}

bool isResultDocument(const std::string& text) {
  try {
    (void)cutpoly::resultFromJson(text);
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

void printWitnessEnvelope(const std::vector<cutpoly::TContactWitness>& witnesses,
                          const cutpoly::RationalPoint* query_point) {
  std::cout << "{";
  if (query_point != nullptr) {
    std::cout << "\"query_point\":[\"" << query_point->x.str() << "\",\""
              << query_point->y.str() << "\"],\"found\":"
              << (witnesses.empty() ? "false" : "true") << ",";
  }
  std::cout << "\"count\":" << witnesses.size() << ",\"witnesses\":"
            << cutpoly::witnessesToJson(witnesses, true) << "}\n";
}

cutpoly::Request benchmarkRequest(std::size_t size) {
  if (size < 2 || size > 200) throw std::invalid_argument("benchmark size must be 2..200");
  cutpoly::Request request;
  request.operation = cutpoly::Operation::Intersection;
  request.subject.fill_rule = cutpoly::FillRule::EvenOdd;
  request.clip.fill_rule = cutpoly::FillRule::EvenOdd;
  for (std::size_t row = 0; row < size; ++row) {
    const std::int64_t y = static_cast<std::int64_t>(row * 4);
    request.subject.rings.push_back({{0, y}, {static_cast<std::int64_t>(size * 4), y},
                                     {static_cast<std::int64_t>(size * 4), y + 2}, {0, y + 2}});
  }
  for (std::size_t column = 0; column < size; ++column) {
    const std::int64_t x = static_cast<std::int64_t>(column * 4 + 1);
    request.clip.rings.push_back({{x, -1}, {x + 2, -1},
                                  {x + 2, static_cast<std::int64_t>(size * 4)},
                                  {x, static_cast<std::int64_t>(size * 4)}});
  }
  return request;
}

void usage() {
  std::cerr << "usage:\n"
            << "  cutpoly overlay <request.json>\n"
            << "  cutpoly validate <request.json> [grid-resolution]\n"
            << "  cutpoly inspect <request-or-result.json> --point <x> <y>\n"
            << "  cutpoly witness <request-or-result.json> [--point <x> <y>]\n"
            << "  (alias: cutpoly contact|query ...; --contact is a --point alias)\n"
            << "  cutpoly convert <legacy-v1.cut> <request-v2.json>\n"
            << "  cutpoly benchmark <size>\n";
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) {
      usage();
      return 2;
    }
    const std::string command = argv[1];
    cutpoly::Engine engine;
    if (command == "overlay" && argc == 3) {
      const auto request = cutpoly::requestFromJson(readFile(argv[2]));
      std::cout << cutpoly::resultToJson(engine.overlay(request), true) << "\n";
      return 0;
    }
    if (command == "validate" && (argc == 3 || argc == 4)) {
      const auto request = cutpoly::requestFromJson(readFile(argv[2]));
      const auto result = engine.overlay(request);
      const std::size_t resolution = argc == 4 ? std::stoul(argv[3]) : 48;
      const auto report = engine.verify(request, result, resolution);
      std::cout << cutpoly::verificationToJson(report, true) << "\n";
      return report.ok ? 0 : 1;
    }
    if (command == "inspect" && argc == 6 && std::string(argv[3]) == "--point") {
      const std::string document = readFile(argv[2]);
      const cutpoly::RationalPoint exact_point =
          parseExactPointPair(argv[4], argv[5]);
      // The cartographer may point at a saved overlay result and reopen it.
      if (isResultDocument(document)) {
        const cutpoly::Result result = cutpoly::resultFromJson(document);
        printWitnessEnvelope(
            cutpoly::findTContactWitnesses(result, exact_point), &exact_point);
        return 0;
      }
      // A request document keeps the original point-location answer and also
      // reports any exact T-contact witness at the queried coordinate.
      const auto request = cutpoly::requestFromJson(document);
      const auto location = engine.inspect(request, parseDecimal(argv[4]),
                                           parseDecimal(argv[5]));
      const auto witnesses = engine.inspectTContacts(request, exact_point);
      std::cout << "{\"subject_inside\":" << (location.subject_inside ? "true" : "false")
                << ",\"clip_inside\":" << (location.clip_inside ? "true" : "false")
                << ",\"result_inside\":" << (location.result_inside ? "true" : "false")
                << ",\"on_subject_boundary\":"
                << (location.on_subject_boundary ? "true" : "false")
                << ",\"on_clip_boundary\":"
                << (location.on_clip_boundary ? "true" : "false")
                << ",\"t_witnesses\":" << cutpoly::witnessesToJson(witnesses, true)
                << "}\n";
      return 0;
    }
    if ((command == "witness" || command == "contact" || command == "query") &&
        argc >= 3) {
      const std::string document = readFile(argv[2]);
      std::optional<cutpoly::RationalPoint> query_point;
      for (int index = 3; index < argc; ++index) {
        if ((std::string(argv[index]) == "--point" ||
             std::string(argv[index]) == "--contact") &&
            index + 2 < argc) {
          query_point = parseExactPointPair(argv[index + 1], argv[index + 2]);
          break;
        }
      }
      std::vector<cutpoly::TContactWitness> witnesses;
      if (isResultDocument(document)) {
        const cutpoly::Result result = cutpoly::resultFromJson(document);
        witnesses = query_point.has_value()
                        ? cutpoly::findTContactWitnesses(result, *query_point)
                        : result.t_witnesses;
      } else {
        const auto request = cutpoly::requestFromJson(document);
        if (query_point.has_value()) {
          witnesses = engine.inspectTContacts(request, *query_point);
        } else {
          witnesses = engine.overlay(request).t_witnesses;
        }
      }
      const cutpoly::RationalPoint* point_pointer =
          query_point.has_value() ? &*query_point : nullptr;
      printWitnessEnvelope(witnesses, point_pointer);
      return 0;
    }
    if (command == "convert" && argc == 4) {
      const auto request = cutpoly::readLegacyV1(readFile(argv[2]));
      writeFile(argv[3], cutpoly::requestToJson(request, true));
      std::cout << "{\"written\":\"" << argv[3] << "\",\"digest\":\""
                << cutpoly::stableDigest(cutpoly::requestToJson(request, false)) << "\"}\n";
      return 0;
    }
    if (command == "benchmark" && argc == 3) {
      const std::size_t size = std::stoul(argv[2]);
      const auto request = benchmarkRequest(size);
      const auto started = std::chrono::steady_clock::now();
      const auto result = engine.overlay(request);
      const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::steady_clock::now() - started);
      const auto report = engine.verify(request, result, std::min<std::size_t>(64, size * 2));
      std::cout << "{\"size\":" << size << ",\"elapsed_us\":" << elapsed.count()
                << ",\"candidate_pairs\":" << result.statistics.candidate_pairs
                << ",\"atomic_edges\":" << result.statistics.atomic_edges
                << ",\"output_rings\":" << result.rings.size()
                << ",\"grid_disagreements\":" << report.grid_disagreements
                << ",\"digest\":\"" << result.digest << "\"}\n";
      return report.ok ? 0 : 1;
    }
    usage();
    return 2;
  } catch (const std::exception& error) {
    std::cerr << "cutpoly: " << error.what() << "\n";
    return 1;
  }
}

#include "cutpoly/engine.hpp"

#include <charconv>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace cutpoly {
namespace {

std::vector<std::string> words(const std::string& line) {
  std::istringstream input(line);
  std::vector<std::string> result;
  std::string word;
  while (input >> word) result.push_back(word);
  return result;
}

std::int64_t integer(const std::string& text, std::size_t line) {
  std::int64_t value{};
  const auto conversion =
      std::from_chars(text.data(), text.data() + text.size(), value);
  if (conversion.ec != std::errc{} || conversion.ptr != text.data() + text.size()) {
    throw std::invalid_argument("v1 line " + std::to_string(line) +
                                ": invalid signed 64-bit integer '" + text + "'");
  }
  return value;
}

}  // namespace

Request readLegacyV1(const std::string& text) {
  std::istringstream input(text);
  std::string line;
  std::size_t line_number = 0;

  auto fail = [&](const std::string& message) {
    return std::invalid_argument("v1 line " + std::to_string(line_number) + ": " + message);
  };

  if (!std::getline(input, line)) {
    throw std::invalid_argument("v1 line 1: legacy snapshot must start with CUTPOLY-V1");
  }
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line != "CUTPOLY-V1") {
    throw std::invalid_argument("v1 line 1: legacy snapshot must start with CUTPOLY-V1");
  }
  ++line_number;

  Request request;
  request.subject.fill_rule = FillRule::EvenOdd;
  request.clip.fill_rule = FillRule::EvenOdd;
  Layer* current = nullptr;
  bool operation_seen = false;
  bool subject_seen = false;
  bool clip_seen = false;

  while (std::getline(input, line)) {
    ++line_number;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const auto fields = words(line);
    if (fields.empty() || fields[0].starts_with('#')) continue;

    if (fields[0] == "operation") {
      if (fields.size() != 2) throw fail("operation record expects exactly one value");
      if (subject_seen || clip_seen) throw fail("operation must precede layer blocks");
      if (operation_seen) throw fail("duplicate operation record");
      try {
        request.operation = parseOperation(fields[1]);
      } catch (const std::invalid_argument&) {
        throw fail("unknown operation name");
      }
      operation_seen = true;
    } else if (fields[0] == "layer") {
      if (fields.size() != 2) throw fail("layer record expects exactly one name");
      if (!operation_seen) throw fail("layer appears before operation");
      if (fields[1] == "subject") {
        if (subject_seen) throw fail("duplicate subject layer");
        subject_seen = true;
        current = &request.subject;
      } else if (fields[1] == "clip") {
        if (clip_seen) throw fail("duplicate clip layer");
        if (!subject_seen) throw fail("clip layer must follow the subject layer");
        clip_seen = true;
        current = &request.clip;
      } else {
        throw fail("unknown layer name");
      }
    } else if (fields[0] == "ring") {
      if (current == nullptr) throw fail("ring appears outside a layer block");
      if (fields.size() < 7 || fields.size() % 2 == 0) {
        throw fail("ring needs at least three x/y coordinate pairs");
      }
      IntRing ring;
      for (std::size_t i = 1; i + 1 < fields.size(); i += 2) {
        ring.push_back({integer(fields[i], line_number),
                        integer(fields[i + 1], line_number)});
      }
      current->rings.push_back(std::move(ring));
    } else {
      throw fail("unknown record");
    }
  }

  if (!operation_seen) {
    throw std::invalid_argument("v1 snapshot is missing the operation record");
  }
  if (!subject_seen) {
    throw std::invalid_argument("v1 snapshot is missing the subject layer");
  }
  if (!clip_seen) {
    throw std::invalid_argument("v1 snapshot is missing the clip layer");
  }
  return request;
}

std::string writeLegacyV1(const Request& request) {
  if (request.subject.fill_rule != FillRule::EvenOdd ||
      request.clip.fill_rule != FillRule::EvenOdd) {
    throw std::invalid_argument("v1 can only represent even_odd fill rules");
  }
  std::ostringstream out;
  out << "CUTPOLY-V1\noperation " << toString(request.operation) << "\n";
  const auto write_layer = [&](const char* name, const Layer& layer) {
    out << "layer " << name << "\n";
    for (const auto& ring : layer.rings) {
      out << "ring";
      for (const auto& point : ring) out << " " << point.x << " " << point.y;
      out << "\n";
    }
  };
  write_layer("subject", request.subject);
  write_layer("clip", request.clip);
  return out.str();
}

std::string stableDigest(const std::string& bytes) {
  std::uint64_t hash = 1469598103934665603ULL;
  for (const unsigned char byte : bytes) {
    hash ^= byte;
    hash *= 1099511628211ULL;
  }
  std::ostringstream out;
  out << "fnv1a64:" << std::hex << std::setfill('0') << std::setw(16) << hash;
  return out.str();
}

}  // namespace cutpoly

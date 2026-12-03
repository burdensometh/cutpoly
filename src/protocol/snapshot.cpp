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
    throw std::invalid_argument("invalid v1 integer at line " + std::to_string(line));
  }
  return value;
}

}  // namespace

Request readLegacyV1(const std::string& text) {
  std::istringstream input(text);
  std::string line;
  std::size_t line_number = 0;
  if (!std::getline(input, line) || line != "CUTPOLY-V1") {
    throw std::invalid_argument("legacy snapshot must start with CUTPOLY-V1");
  }
  ++line_number;
  Request request;
  request.subject.blocks.push_back({{}, FillRule::EvenOdd});
  request.clip.blocks.push_back({{}, FillRule::EvenOdd});
  Layer* current = nullptr;
  while (std::getline(input, line)) {
    ++line_number;
    const auto fields = words(line);
    if (fields.empty() || fields[0].starts_with('#')) continue;
    if (fields[0] == "operation" && fields.size() == 2) {
      request.operation = parseOperation(fields[1]);
    } else if (fields[0] == "layer" && fields.size() == 2) {
      if (fields[1] == "subject") current = &request.subject;
      else if (fields[1] == "clip") current = &request.clip;
      else throw std::invalid_argument("invalid v1 layer at line " + std::to_string(line_number));
    } else if (fields[0] == "ring" && fields.size() >= 7 && fields.size() % 2 == 1) {
      if (current == nullptr) {
        throw std::invalid_argument("v1 ring appears before layer at line " +
                                    std::to_string(line_number));
      }
      IntRing ring;
      for (std::size_t i = 1; i < fields.size(); i += 2) {
        ring.push_back({integer(fields[i], line_number),
                        integer(fields[i + 1], line_number)});
      }
      current->blocks.front().rings.push_back(std::move(ring));
    } else {
      throw std::invalid_argument("unknown v1 record at line " +
                                  std::to_string(line_number));
    }
  }
  return request;
}

std::string writeLegacyV1(const Request& request) {
  const auto single_even_odd_block = [](const Layer& layer) {
    return layer.blocks.empty() ||
           (layer.blocks.size() == 1 &&
            layer.blocks.front().fill_rule == FillRule::EvenOdd);
  };
  if (!single_even_odd_block(request.subject) ||
      !single_even_odd_block(request.clip)) {
    throw std::invalid_argument(
        "v1 can only represent single-block even_odd layers");
  }
  std::ostringstream out;
  out << "CUTPOLY-V1\noperation " << toString(request.operation) << "\n";
  const auto write_layer = [&](const char* name, const Layer& layer) {
    out << "layer " << name << "\n";
    if (layer.blocks.empty()) return;
    for (const auto& ring : layer.blocks.front().rings) {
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

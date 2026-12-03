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
            << "  cutpoly inspect <request.json> --point <x> <y>\n"
            << "  cutpoly convert <legacy-v1.cut> <request-v2.json>\n"
            << "  cutpoly split <request.json> <axis:x|y> <cut> [stitch-job.json]\n"
            << "  cutpoly stitch <stitch-job.json>\n"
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
    if ((command == "stitch" || command == "merge-pieces") && argc == 3) {
      const auto job = cutpoly::stitchJobFromJson(readFile(argv[2]));
      const auto report = cutpoly::stitchPieces(job);
      std::cout << cutpoly::stitchReportToJson(report, true) << "\n";
      if (report.equivalence.checked &&
          (!report.equivalence.area_match ||
           !report.equivalence.digest_match ||
           (report.verification.has_value() && !report.verification->ok))) {
        return 3;
      }
      return 0;
    }
    if (command == "split" && (argc == 5 || argc == 6)) {
      const auto request = cutpoly::requestFromJson(readFile(argv[2]));
      const std::string axis = argv[3];
      if (axis != "x" && axis != "y") {
        throw std::invalid_argument("split axis must be x or y");
      }
      const std::int64_t cut = static_cast<std::int64_t>(std::stoll(argv[4]));
      const auto split = cutpoly::splitRequestAxis(request, axis[0], cut);
      const auto job = cutpoly::stitchJobFromSplit(split);
      const std::string json = cutpoly::stitchJobToJson(job, true);
      if (argc == 6) {
        writeFile(argv[5], json);
        std::cout << "{\"written\":\"" << argv[5] << "\",\"seam\":\""
                  << split.seam.id << "\"}\n";
      } else {
        std::cout << json << "\n";
      }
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
      const auto request = cutpoly::requestFromJson(readFile(argv[2]));
      const auto location = engine.inspect(request, parseDecimal(argv[4]),
                                           parseDecimal(argv[5]));
      std::cout << "{\"subject_inside\":" << (location.subject_inside ? "true" : "false")
                << ",\"clip_inside\":" << (location.clip_inside ? "true" : "false")
                << ",\"result_inside\":" << (location.result_inside ? "true" : "false")
                << ",\"on_subject_boundary\":"
                << (location.on_subject_boundary ? "true" : "false")
                << ",\"on_clip_boundary\":"
                << (location.on_clip_boundary ? "true" : "false") << "}\n";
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

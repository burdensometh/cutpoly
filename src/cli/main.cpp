#include "cutpoly/engine.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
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

void writeFileAtomic(const std::string& path, const std::string& bytes) {
  const std::filesystem::path target(path);
  if (path.empty() || target.filename().empty()) {
    throw std::runtime_error("invalid output path: " + path);
  }
  const std::filesystem::path directory =
      target.parent_path().empty() ? std::filesystem::path(".") : target.parent_path();
  const std::filesystem::path temporary =
      directory / (target.filename().string() + ".tmp-migration");
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("cannot open temporary output: " + temporary.string());
    output << bytes;
    if (!output.flush()) {
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
      throw std::runtime_error("failed to write temporary output: " + temporary.string());
    }
  }
  std::error_code rename_error;
  std::filesystem::rename(temporary, target, rename_error);
  if (rename_error) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    throw std::runtime_error("failed to finalize output: " + path);
  }
}

void ensureDistinctPaths(const std::string& input_path, const std::string& output_path) {
  std::error_code input_error;
  std::error_code output_error;
  const auto input_canonical = std::filesystem::weakly_canonical(input_path, input_error);
  const auto output_canonical = std::filesystem::weakly_canonical(output_path, output_error);
  if (!input_error && !output_error && input_canonical == output_canonical) {
    throw std::runtime_error("refusing to overwrite the legacy input file: " + input_path);
  }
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
      const std::string input_path = argv[2];
      const std::string output_path = argv[3];
      const std::string sidecar_path = output_path + ".digest";
      ensureDistinctPaths(input_path, output_path);
      ensureDistinctPaths(input_path, sidecar_path);

      // Parse and serialize completely before touching any output path, so a
      // rejected snapshot leaves the filesystem untouched.
      const std::string legacy_bytes = readFile(input_path);
      const auto request = cutpoly::readLegacyV1(legacy_bytes);
      const std::string canonical_bytes = cutpoly::requestToJson(request, false);
      const std::string digest = cutpoly::stableDigest(canonical_bytes);

      writeFileAtomic(output_path, canonical_bytes);
      try {
        writeFileAtomic(sidecar_path, digest + "\n");
      } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(output_path, ignored);
        std::filesystem::remove(sidecar_path, ignored);
        throw;
      }
      std::cout << "{\"written\":\"" << output_path << "\",\"digest_file\":\""
                << sidecar_path << "\",\"digest\":\"" << digest
                << "\",\"bytes\":" << canonical_bytes.size() << "}\n";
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

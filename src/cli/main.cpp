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

struct ProjectionFlags {
  bool has_layer{false};
  cutpoly::ProjectionLayer layer{cutpoly::ProjectionLayer::Clip};
  bool has_scale{false};
  cutpoly::Rational scale{1};
  bool has_translate{false};
  cutpoly::Rational translate_x{0};
  cutpoly::Rational translate_y{0};
};

ProjectionFlags parseProjectionFlags(int argc, char** argv, int first) {
  ProjectionFlags flags;
  for (int index = first; index < argc; ++index) {
    const std::string flag = argv[index];
    auto value_of = [&](const std::string& name) -> std::string {
      if (index + 1 >= argc) {
        throw std::invalid_argument("missing value for " + name);
      }
      return argv[++index];
    };
    if (flag == "--project" || flag == "--project-layer" || flag == "--layer") {
      const std::string value = value_of(flag);
      if (value == "subject" || value == "0") {
        flags.layer = cutpoly::ProjectionLayer::Subject;
      } else if (value == "clip" || value == "1") {
        flags.layer = cutpoly::ProjectionLayer::Clip;
      } else {
        throw std::invalid_argument("--project must be \"subject\" or \"clip\"");
      }
      flags.has_layer = true;
    } else if (flag == "--scale" || flag == "--scale-ratio") {
      flags.scale = cutpoly::Rational::parseText(value_of(flag));
      flags.has_scale = true;
    } else if (flag == "--translate" || flag == "--offset") {
      const std::string value = value_of(flag);
      const auto comma = value.find(',');
      if (comma == std::string::npos) {
        throw std::invalid_argument("--translate must be \"x,y\"");
      }
      flags.translate_x = cutpoly::Rational::parseText(value.substr(0, comma));
      flags.translate_y =
          cutpoly::Rational::parseText(value.substr(comma + 1));
      flags.has_translate = true;
    } else {
      throw std::invalid_argument("unknown overlay option: " + flag);
    }
  }
  return flags;
}

void applyProjectionFlags(cutpoly::Request& request,
                          const ProjectionFlags& flags) {
  if (!flags.has_layer && !flags.has_scale && !flags.has_translate) return;
  cutpoly::Projection projection =
      request.projection.value_or(cutpoly::Projection{});
  if (flags.has_layer) projection.source = flags.layer;
  if (flags.has_scale) projection.scale = flags.scale;
  if (flags.has_translate) {
    projection.translate_x = flags.translate_x;
    projection.translate_y = flags.translate_y;
  }
  if (projection.scale.isZero()) {
    throw std::invalid_argument(
        "projection scale must be a non-zero rational ratio");
  }
  request.projection = projection;
}

std::string projectionSummary(const std::optional<cutpoly::Projection>& projection) {
  if (!projection.has_value()) {
    return "No projection: subject and clip use their original shared integer "
           "coordinates; result rings, contacts and inspect points are in "
           "that frame.";
  }
  const cutpoly::Projection& p = *projection;
  const std::string source = cutpoly::toString(p.source);
  const std::string target = cutpoly::toString(
      p.source == cutpoly::ProjectionLayer::Subject
          ? cutpoly::ProjectionLayer::Clip
          : cutpoly::ProjectionLayer::Subject);
  return "Projecting the " + source +
         " layer into the " + target +
         " coordinate frame with exact rational scale " + p.scale.str() +
         " and translation (" + p.translate_x.str() + ", " +
         p.translate_y.str() +
         "). Overlay rings, contact witnesses and inspect --point queries all "
         "use the " + target + " target coordinate system.";
}

cutpoly::Request loadRequestWithFlags(const std::string& path, int argc,
                                     char** argv, int flag_first) {
  cutpoly::Request request = cutpoly::requestFromJson(readFile(path));
  applyProjectionFlags(request, parseProjectionFlags(argc, argv, flag_first));
  return request;
}

void usage() {
  std::cerr << "usage:\n"
            << "  cutpoly overlay <request.json> [--project subject|clip] "
               "[--scale n/d] [--translate x,y]\n"
            << "  cutpoly validate <request.json> [grid-resolution]\n"
            << "  cutpoly inspect <request.json> --point <x> <y>\n"
            << "  cutpoly explain <request.json>\n"
            << "  cutpoly convert <legacy-v1.cut> <request-v2.json>\n"
            << "  cutpoly benchmark <size>\n";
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

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) {
      usage();
      return 2;
    }
    const std::string command = argv[1];
    cutpoly::Engine engine;
    if (command == "overlay" && argc >= 3) {
      const auto request = loadRequestWithFlags(argv[2], argc, argv, 3);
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
      // The point is an exact token in the shared target frame; parsing it as
      // Rational keeps boundary queries consistent with exact contacts/rings.
      const cutpoly::Rational point_x = cutpoly::Rational::parseText(argv[4]);
      const cutpoly::Rational point_y = cutpoly::Rational::parseText(argv[5]);
      const auto location =
          engine.inspect(request, cutpoly::RationalPoint{point_x, point_y});
      std::cout << "{\"subject_inside\":" << (location.subject_inside ? "true" : "false")
                << ",\"clip_inside\":" << (location.clip_inside ? "true" : "false")
                << ",\"result_inside\":" << (location.result_inside ? "true" : "false")
                << ",\"on_subject_boundary\":"
                << (location.on_subject_boundary ? "true" : "false")
                << ",\"on_clip_boundary\":"
                << (location.on_clip_boundary ? "true" : "false")
                << ",\"point_exact\":[\"" << point_x.str() << "\",\""
                << point_y.str() << "\"]"
                << ",\"coordinate_frame\":\"target\""
                << ",\"projection\":"
                << cutpoly::projectionToJson(request.projection, false)
                << "}\n";
      return 0;
    }
    if (command == "explain" && argc == 3) {
      const auto request = cutpoly::requestFromJson(readFile(argv[2]));
      std::cout << "{\n  \"coordinate_frame\": \"target\",\n"
                << "  \"summary\": \"" << projectionSummary(request.projection)
                << "\",\n  \"projection\": "
                << cutpoly::projectionToJson(request.projection, true)
                << "\n}\n";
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

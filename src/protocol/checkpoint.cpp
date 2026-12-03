#include "cutpoly/engine.hpp"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace cutpoly {
namespace {

constexpr const char* kMagic = "CUTPOLY-SNAPSHOT-V1";

std::string rationalToken(const Rational& value) { return value.str(); }

Rational parseRational(const std::string& token, std::size_t line) {
  const auto slash = token.find('/');
  BigInt numerator;
  BigInt denominator = 1;
  if (slash == std::string::npos) {
    numerator = BigInt(token);
  } else {
    numerator = BigInt(token.substr(0, slash));
    denominator = BigInt(token.substr(slash + 1));
  }
  (void)line;
  return {std::move(numerator), std::move(denominator)};
}

std::size_t parseIndex(const std::string& token, std::size_t line) {
  std::size_t value = 0;
  const auto* first = token.data();
  const auto* last = token.data() + token.size();
  const auto result = std::from_chars(first, last, value);
  if (result.ec != std::errc{} || result.ptr != last) {
    throw std::invalid_argument("snapshot line " + std::to_string(line) +
                                ": malformed unsigned integer '" + token + "'");
  }
  return value;
}

std::int64_t parseSigned(const std::string& token, std::size_t line) {
  std::int64_t value = 0;
  const auto* first = token.data();
  const auto* last = token.data() + token.size();
  const auto result = std::from_chars(first, last, value);
  if (result.ec != std::errc{} || result.ptr != last) {
    throw std::invalid_argument("snapshot line " + std::to_string(line) +
                                ": malformed signed integer '" + token + "'");
  }
  return value;
}

unsigned parseUnsigned(const std::string& token, std::size_t line) {
  unsigned value = 0;
  const auto* first = token.data();
  const auto* last = token.data() + token.size();
  const auto result = std::from_chars(first, last, value);
  if (result.ec != std::errc{} || result.ptr != last) {
    throw std::invalid_argument("snapshot line " + std::to_string(line) +
                                ": malformed unsigned field '" + token + "'");
  }
  return value;
}

std::vector<std::string> split(const std::string& line, char delimiter) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true) {
    const auto pos = line.find(delimiter, start);
    if (pos == std::string::npos) {
      parts.push_back(line.substr(start));
      break;
    }
    parts.push_back(line.substr(start, pos - start));
    start = pos + 1;
  }
  return parts;
}

std::string joinStrings(const std::vector<std::string>& values,
                        const std::string& delimiter) {
  std::string joined;
  for (std::size_t i = 0; i < values.size(); ++i) {
    if (i != 0) joined += delimiter;
    joined += values[i];
  }
  return joined;
}

}  // namespace

std::string encodeStageSnapshot(const StageSnapshot& snapshot) {
  std::ostringstream out;
  out << kMagic << "\n";
  out << "PHASE " << snapshot.phase << "\n";
  out << "FILL " << toString(snapshot.subject_fill) << " "
      << toString(snapshot.clip_fill) << "\n";
  out << "REQ_DIGEST " << snapshot.request_digest << "\n";
  // Compact canonical JSON never contains newlines, so the request summary
  // occupies exactly one self-delimited record.
  out << "REQ_JSON " << snapshot.request_json << "\n";
  const auto& stats = snapshot.statistics;
  out << "STATS " << stats.input_rings << " " << stats.input_segments << " "
      << stats.candidate_pairs << " " << stats.exact_intersections << " "
      << stats.atomic_edges << " " << stats.selected_edges << " "
      << stats.output_rings << "\n";

  out << "NODES " << snapshot.nodes.size() << "\n";
  for (const auto& node : snapshot.nodes) {
    out << "NODE " << rationalToken(node.x) << " " << rationalToken(node.y) << "\n";
  }

  out << "SOURCES " << snapshot.sources.size() << "\n";
  for (const auto& source : snapshot.sources) {
    out << "SRC " << source.id << " " << source.layer << " " << source.ring
        << " " << source.edge << " " << source.ax << " " << source.ay << " "
        << source.bx << " " << source.by << "\n";
  }

  out << "ATOMS " << snapshot.atomic_edges.size() << "\n";
  for (const auto& atom : snapshot.atomic_edges) {
    out << "ATOM " << atom.a << " " << atom.b << " " << atom.layer_mask << " ";
    for (std::size_t i = 0; i < atom.source_segments.size(); ++i) {
      if (i != 0) out << ",";
      out << atom.source_segments[i];
    }
    out << "\n";
  }

  out << "CONTACTS " << snapshot.contacts.size() << "\n";
  for (const auto& contact : snapshot.contacts) {
    out << "CONTACT " << static_cast<int>(contact.kind) << " " << contact.point;
    if (contact.overlap_end.has_value()) {
      out << " " << *contact.overlap_end;
    } else {
      out << " -";
    }
    out << " " << contact.first_segment << " " << contact.second_segment << "\n";
  }

  out << "SELECTED " << snapshot.selected_edges.size() << "\n";
  for (const auto& directed : snapshot.selected_edges) {
    out << "DIRECT " << directed.atomic_edge << " "
        << (directed.reversed ? 1 : 0) << "\n";
  }

  out << "RECEIPTS " << joinStrings(snapshot.receipts, ",") << "\n";
  const std::string body = out.str();
  out << "CHECKSUM " << stableDigest(body) << "\n";
  return out.str();
}

StageSnapshot decodeStageSnapshot(const std::string& text) {
  StageSnapshot snapshot;
  std::istringstream input(text);
  std::string line;
  std::size_t line_number = 0;
  std::size_t declared_nodes = 0;
  std::size_t node_count = 0;
  std::size_t declared_sources = 0;
  std::size_t source_count = 0;
  std::size_t declared_atoms = 0;
  std::size_t atom_count = 0;
  std::size_t declared_contacts = 0;
  std::size_t contact_count = 0;
  std::size_t declared_selected = 0;
  std::size_t selected_count = 0;
  bool saw_magic = false;
  bool saw_phase = false;
  bool saw_fill = false;
  bool saw_digest = false;
  bool saw_request = false;
  bool saw_stats = false;
  bool saw_receipts = false;
  std::string body_accumulator;
  std::string checksum_value;

  auto require_tokens = [&](const std::vector<std::string>& tokens,
                            std::size_t count, const char* record) {
    if (tokens.size() != count) {
      throw std::invalid_argument("snapshot line " + std::to_string(line_number) +
                                  ": " + record + " expects " +
                                  std::to_string(count) + " fields");
    }
  };

  while (std::getline(input, line)) {
    ++line_number;
    if (line.empty()) {
      throw std::invalid_argument("snapshot line " + std::to_string(line_number) +
                                  ": empty record");
    }
    if (line.starts_with("CHECKSUM ")) {
      const auto tokens = split(line, ' ');
      require_tokens(tokens, 2, "CHECKSUM");
      checksum_value = tokens[1];
      continue;
    }
    body_accumulator += line;
    body_accumulator += '\n';

    if (line_number == 1) {
      if (line != kMagic) {
        throw std::invalid_argument("snapshot must start with " +
                                    std::string(kMagic));
      }
      saw_magic = true;
      continue;
    }

    const auto tokens = split(line, ' ');
    const std::string& tag = tokens.front();
    if (tag == "PHASE") {
      require_tokens(tokens, 2, "PHASE");
      snapshot.phase = tokens[1];
      if (snapshot.phase != "noded" && snapshot.phase != "selected") {
        throw std::invalid_argument(
            "snapshot phase must be 'noded' or 'selected', got: " +
            snapshot.phase);
      }
      saw_phase = true;
    } else if (tag == "FILL") {
      require_tokens(tokens, 3, "FILL");
      snapshot.subject_fill = parseFillRule(tokens[1]);
      snapshot.clip_fill = parseFillRule(tokens[2]);
      saw_fill = true;
    } else if (tag == "REQ_DIGEST") {
      require_tokens(tokens, 2, "REQ_DIGEST");
      snapshot.request_digest = tokens[1];
      saw_digest = true;
    } else if (tag == "REQ_JSON") {
      if (tokens.size() < 2) {
        throw std::invalid_argument("snapshot line " + std::to_string(line_number) +
                                    ": REQ_JSON record is empty");
      }
      snapshot.request_json = line.substr(std::string("REQ_JSON ").size());
      saw_request = true;
    } else if (tag == "STATS") {
      require_tokens(tokens, 8, "STATS");
      snapshot.statistics.input_rings = parseIndex(tokens[1], line_number);
      snapshot.statistics.input_segments = parseIndex(tokens[2], line_number);
      snapshot.statistics.candidate_pairs = parseIndex(tokens[3], line_number);
      snapshot.statistics.exact_intersections = parseIndex(tokens[4], line_number);
      snapshot.statistics.atomic_edges = parseIndex(tokens[5], line_number);
      snapshot.statistics.selected_edges = parseIndex(tokens[6], line_number);
      snapshot.statistics.output_rings = parseIndex(tokens[7], line_number);
      saw_stats = true;
    } else if (tag == "NODES") {
      require_tokens(tokens, 2, "NODES");
      declared_nodes = parseIndex(tokens[1], line_number);
      snapshot.nodes.reserve(declared_nodes);
    } else if (tag == "NODE") {
      require_tokens(tokens, 3, "NODE");
      snapshot.nodes.push_back(
          {parseRational(tokens[1], line_number),
           parseRational(tokens[2], line_number)});
      ++node_count;
    } else if (tag == "SOURCES") {
      require_tokens(tokens, 2, "SOURCES");
      declared_sources = parseIndex(tokens[1], line_number);
      snapshot.sources.reserve(declared_sources);
    } else if (tag == "SRC") {
      require_tokens(tokens, 9, "SRC");
      StageSnapshot::SnapshotSource source;
      source.id = parseIndex(tokens[1], line_number);
      source.layer = parseIndex(tokens[2], line_number);
      source.ring = parseIndex(tokens[3], line_number);
      source.edge = parseIndex(tokens[4], line_number);
      source.ax = parseSigned(tokens[5], line_number);
      source.ay = parseSigned(tokens[6], line_number);
      source.bx = parseSigned(tokens[7], line_number);
      source.by = parseSigned(tokens[8], line_number);
      if (source.id != source_count) {
        throw std::invalid_argument(
            "snapshot source ids must be dense and ordered (line " +
            std::to_string(line_number) + ")");
      }
      if (source.layer > 1) {
        throw std::invalid_argument("snapshot source layer must be 0 or 1");
      }
      snapshot.sources.push_back(std::move(source));
      ++source_count;
    } else if (tag == "ATOMS") {
      require_tokens(tokens, 2, "ATOMS");
      declared_atoms = parseIndex(tokens[1], line_number);
      snapshot.atomic_edges.reserve(declared_atoms);
    } else if (tag == "ATOM") {
      if (tokens.size() < 4) {
        throw std::invalid_argument("snapshot line " + std::to_string(line_number) +
                                    ": ATOM expects at least 4 fields");
      }
      StageSnapshot::SnapshotAtomicEdge atom;
      atom.a = parseIndex(tokens[1], line_number);
      atom.b = parseIndex(tokens[2], line_number);
      atom.layer_mask = parseUnsigned(tokens[3], line_number);
      if (!tokens[4].empty()) {
        for (const auto& id_token : split(tokens[4], ',')) {
          atom.source_segments.push_back(parseIndex(id_token, line_number));
        }
      }
      snapshot.atomic_edges.push_back(std::move(atom));
      ++atom_count;
    } else if (tag == "CONTACTS") {
      require_tokens(tokens, 2, "CONTACTS");
      declared_contacts = parseIndex(tokens[1], line_number);
      snapshot.contacts.reserve(declared_contacts);
    } else if (tag == "CONTACT") {
      require_tokens(tokens, 6, "CONTACT");
      StageSnapshot::SnapshotContact contact;
      const int kind = static_cast<int>(parseSigned(tokens[1], line_number));
      if (kind < 0 || kind > 3) {
        throw std::invalid_argument("snapshot contact kind out of range");
      }
      contact.kind = static_cast<ContactKind>(kind);
      contact.point = parseIndex(tokens[2], line_number);
      if (tokens[3] != "-") {
        contact.overlap_end = parseIndex(tokens[3], line_number);
      }
      contact.first_segment = parseIndex(tokens[4], line_number);
      contact.second_segment = parseIndex(tokens[5], line_number);
      snapshot.contacts.push_back(std::move(contact));
      ++contact_count;
    } else if (tag == "SELECTED") {
      require_tokens(tokens, 2, "SELECTED");
      declared_selected = parseIndex(tokens[1], line_number);
      snapshot.selected_edges.reserve(declared_selected);
    } else if (tag == "DIRECT") {
      require_tokens(tokens, 3, "DIRECT");
      StageSnapshot::SnapshotDirectedEdge directed;
      directed.atomic_edge = parseIndex(tokens[1], line_number);
      const unsigned direction = parseUnsigned(tokens[2], line_number);
      if (direction > 1) {
        throw std::invalid_argument("snapshot directed flag must be 0 or 1");
      }
      directed.reversed = direction == 1;
      snapshot.selected_edges.push_back(std::move(directed));
      ++selected_count;
    } else if (tag == "RECEIPTS") {
      require_tokens(tokens, 2, "RECEIPTS");
      if (!tokens[1].empty()) snapshot.receipts = split(tokens[1], ',');
      saw_receipts = true;
    } else {
      throw std::invalid_argument("snapshot line " + std::to_string(line_number) +
                                  ": unknown record '" + tag + "'");
    }
  }

  // A complete receipt must carry every section and a valid checksum.
  if (!saw_magic || !saw_phase || !saw_fill || !saw_digest || !saw_request ||
      !saw_stats || !saw_receipts || checksum_value.empty()) {
    throw std::invalid_argument(
        "snapshot is incomplete: required sections or checksum are missing");
  }
  if (stableDigest(body_accumulator) != checksum_value) {
    throw std::invalid_argument(
        "snapshot checksum mismatch: receipt is corrupt or truncated");
  }
  if (node_count != declared_nodes || source_count != declared_sources ||
      atom_count != declared_atoms || contact_count != declared_contacts ||
      selected_count != declared_selected) {
    throw std::invalid_argument(
        "snapshot section counts do not match the materialized records");
  }
  // An all-zero receipt (no nodes, sources or atoms) is the legitimate encoding
  // of an empty request, not a truncated one: completeness is already proven by
  // the checksum and the section-count match above. The only structural
  // invariant needed is that any atomic edge has somewhere to point, which the
  // cross-reference bounds checks below enforce.

  // Rebuild the request from the embedded summary, then prove the summary was
  // not swapped: the canonical re-encoding must hash to the stored digest.
  snapshot.request = requestFromJson(snapshot.request_json);
  const std::string reencoded = requestToJson(snapshot.request, false);
  if (stableDigest(reencoded) != snapshot.request_digest) {
    throw std::invalid_argument(
        "snapshot request digest does not match the embedded request summary");
  }
  if (snapshot.request.subject.fill_rule != snapshot.subject_fill ||
      snapshot.request.clip.fill_rule != snapshot.clip_fill) {
    throw std::invalid_argument(
        "snapshot fill rules disagree with the embedded request summary");
  }
  snapshot.operation = snapshot.request.operation;

  // Bounds-check every cross-reference so a corrupt receipt can never index
  // outside the materialized tables.
  for (const auto& atom : snapshot.atomic_edges) {
    if (atom.a >= node_count || atom.b >= node_count || atom.a == atom.b) {
      throw std::invalid_argument("snapshot atomic edge references invalid nodes");
    }
    for (const auto source_id : atom.source_segments) {
      if (source_id >= source_count) {
        throw std::invalid_argument(
            "snapshot atomic edge references an unknown source segment");
      }
    }
  }
  for (const auto& contact : snapshot.contacts) {
    if (contact.point >= node_count ||
        (contact.overlap_end.has_value() && *contact.overlap_end >= node_count) ||
        contact.first_segment >= source_count ||
        contact.second_segment >= source_count) {
      throw std::invalid_argument("snapshot contact references unknown records");
    }
  }
  for (const auto& directed : snapshot.selected_edges) {
    if (directed.atomic_edge >= atom_count) {
      throw std::invalid_argument(
          "snapshot selected edge references an unknown atomic edge");
    }
  }

  // Phase/receipt consistency: the receipt chain must match the phase, and a
  // 'selected' receipt must actually materialize selected directed edges.
  const std::vector<std::string> noded_receipts = {"parsed", "noded"};
  const std::vector<std::string> selected_receipts = {"parsed", "noded",
                                                       "selected"};
  if (snapshot.phase == "noded" && snapshot.receipts != noded_receipts) {
    throw std::invalid_argument(
        "snapshot noded receipt must carry exactly parsed,noded");
  }
  if (snapshot.phase == "selected") {
    if (snapshot.receipts != selected_receipts) {
      throw std::invalid_argument(
          "snapshot selected receipt must carry exactly parsed,noded,selected");
    }
    if (selected_count != snapshot.statistics.selected_edges) {
      throw std::invalid_argument(
          "snapshot selected edge count disagrees with statistics");
    }
  }
  if (atom_count != snapshot.statistics.atomic_edges) {
    throw std::invalid_argument(
        "snapshot atomic edge count disagrees with statistics");
  }
  if (source_count != snapshot.statistics.input_segments) {
    throw std::invalid_argument(
        "snapshot source segment count disagrees with statistics");
  }
  return snapshot;
}

void saveStageSnapshot(const std::string& path, const StageSnapshot& snapshot) {
  // Write to a sibling temporary file and rename into place so the target path
  // only ever names a fully flushed receipt; a crash mid-write cannot leave a
  // half-written file at path (the checksum would reject it anyway).
  const std::string temporary = path + ".tmp";
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) {
      throw std::runtime_error("cannot open checkpoint output: " + temporary);
    }
    output << encodeStageSnapshot(snapshot);
    if (!output) {
      throw std::runtime_error("failed to write checkpoint: " + temporary);
    }
  }
  if (std::rename(temporary.c_str(), path.c_str()) != 0) {
    std::remove(temporary.c_str());
    throw std::runtime_error("failed to finalize checkpoint: " + path);
  }
}

StageSnapshot loadStageSnapshot(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("cannot open checkpoint input: " + path);
  std::ostringstream bytes;
  bytes << input.rdbuf();
  if (bytes.str().empty()) {
    throw std::invalid_argument("checkpoint file is empty: " + path);
  }
  return decodeStageSnapshot(bytes.str());
}

}  // namespace cutpoly

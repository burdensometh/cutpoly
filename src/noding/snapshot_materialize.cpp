#include "internal.hpp"

#include <unordered_map>

namespace cutpoly::internal {
namespace {

// Deterministic index table for every exact node that appears in the receipt.
class NodeTable {
 public:
  std::size_t indexOf(const RationalPoint& point) {
    const std::string key = pointKey(point);
    if (const auto found = index_by_key_.find(key);
        found != index_by_key_.end()) {
      return found->second;
    }
    const std::size_t index = points_.size();
    points_.push_back(point);
    index_by_key_.emplace(std::move(key), index);
    return index;
  }

  std::vector<RationalPoint> take() && { return std::move(points_); }

 private:
  std::vector<RationalPoint> points_;
  std::unordered_map<std::string, std::size_t> index_by_key_;
};

StageSnapshot::SnapshotSource toSnapshotSource(const SourceSegment& source) {
  return {source.a.x,
          source.a.y,
          source.b.x,
          source.b.y,
          source.layer,
          source.ring,
          source.edge,
          source.id};
}

}  // namespace

StageSnapshot buildNodedSnapshot(const Request& request,
                                 const NodingResult& noding,
                                 const Statistics& stats,
                                 const std::vector<std::string>& receipts) {
  StageSnapshot snapshot;
  snapshot.phase = "noded";
  snapshot.request_json = requestToJson(request, false);
  snapshot.request_digest = stableDigest(snapshot.request_json);
  snapshot.request = request;
  snapshot.operation = request.operation;
  snapshot.subject_fill = request.subject.fill_rule;
  snapshot.clip_fill = request.clip.fill_rule;
  snapshot.statistics = stats;
  snapshot.receipts = receipts;
  snapshot.candidate_pairs = noding.candidate_pairs;
  snapshot.exact_intersections = noding.exact_intersections;

  NodeTable nodes;
  snapshot.atomic_edges.reserve(noding.edges.size());
  for (const auto& edge : noding.edges) {
    StageSnapshot::SnapshotAtomicEdge stored;
    stored.a = nodes.indexOf(edge.a);
    stored.b = nodes.indexOf(edge.b);
    stored.source_segments.assign(edge.source_segments.begin(),
                                  edge.source_segments.end());
    stored.layer_mask = edge.layer_mask;
    snapshot.atomic_edges.push_back(std::move(stored));
  }
  snapshot.nodes = std::move(nodes).take();

  snapshot.sources.reserve(noding.sources.size());
  for (const auto& source : noding.sources) {
    snapshot.sources.push_back(toSnapshotSource(source));
  }

  snapshot.contacts.reserve(noding.contacts.size());
  for (const auto& contact : noding.contacts) {
    StageSnapshot::SnapshotContact stored;
    stored.kind = contact.kind;
    stored.point = 0;  // node indices are assigned below once the table is fixed
    stored.first_segment = contact.first_segment;
    stored.second_segment = contact.second_segment;
    snapshot.contacts.push_back(std::move(stored));
  }

  // Contact points were not part of the edge-only table above; assign them now.
  std::unordered_map<std::string, std::size_t> index_by_key;
  index_by_key.reserve(snapshot.nodes.size());
  for (std::size_t i = 0; i < snapshot.nodes.size(); ++i) {
    index_by_key.emplace(pointKey(snapshot.nodes[i]), i);
  }
  for (std::size_t i = 0; i < noding.contacts.size(); ++i) {
    const auto& contact = noding.contacts[i];
    auto ensure = [&](const RationalPoint& point) -> std::size_t {
      const std::string key = pointKey(point);
      if (const auto found = index_by_key.find(key);
          found != index_by_key.end()) {
        return found->second;
      }
      const std::size_t index = snapshot.nodes.size();
      snapshot.nodes.push_back(point);
      index_by_key.emplace(std::move(key), index);
      return index;
    };
    snapshot.contacts[i].point = ensure(contact.point);
    if (contact.overlap_end.has_value()) {
      snapshot.contacts[i].overlap_end = ensure(*contact.overlap_end);
    }
  }
  return snapshot;
}

StageSnapshot buildSelectedSnapshot(StageSnapshot noded_snapshot,
                                    const SelectionResult& selection,
                                    const Statistics& stats,
                                    const std::vector<std::string>& receipts) {
  noded_snapshot.phase = "selected";
  noded_snapshot.statistics = stats;
  noded_snapshot.receipts = receipts;
  noded_snapshot.selected_edges.clear();
  noded_snapshot.selected_edges.reserve(selection.edges.size());
  for (const auto& directed : selection.edges) {
    const auto& atom = noded_snapshot.atomic_edges[directed.atomic_edge];
    const bool reversed = pointKey(directed.a) !=
                          pointKey(noded_snapshot.nodes[atom.a]);
    noded_snapshot.selected_edges.push_back(
        {directed.atomic_edge, reversed});
  }
  return noded_snapshot;
}

NodingResult rebuildNoding(const StageSnapshot& snapshot) {
  NodingResult noding;
  noding.candidate_pairs = snapshot.candidate_pairs;
  noding.exact_intersections = snapshot.exact_intersections;

  noding.sources.reserve(snapshot.sources.size());
  for (const auto& source : snapshot.sources) {
    noding.sources.push_back(
        {{source.ax, source.ay},
         {source.bx, source.by},
         source.layer,
         source.ring,
         source.edge,
         source.id});
  }

  noding.edges.reserve(snapshot.atomic_edges.size());
  for (const auto& atom : snapshot.atomic_edges) {
    AtomicEdge edge;
    edge.a = snapshot.nodes[atom.a];
    edge.b = snapshot.nodes[atom.b];
    edge.source_segments =
        std::set<std::size_t>(atom.source_segments.begin(),
                              atom.source_segments.end());
    edge.layer_mask = atom.layer_mask;
    noding.edges.push_back(std::move(edge));
  }

  noding.contacts.reserve(snapshot.contacts.size());
  for (const auto& contact : snapshot.contacts) {
    Contact rebuilt;
    rebuilt.kind = contact.kind;
    rebuilt.point = snapshot.nodes[contact.point];
    if (contact.overlap_end.has_value()) {
      rebuilt.overlap_end = snapshot.nodes[*contact.overlap_end];
    }
    rebuilt.first_segment = contact.first_segment;
    rebuilt.second_segment = contact.second_segment;
    noding.contacts.push_back(std::move(rebuilt));
  }
  return noding;
}

SelectionResult rebuildSelection(const StageSnapshot& snapshot,
                                 const NodingResult& noding) {
  SelectionResult selection;
  selection.edges.reserve(snapshot.selected_edges.size());
  for (const auto& directed : snapshot.selected_edges) {
    const auto& atom = noding.edges[directed.atomic_edge];
    if (directed.reversed) {
      selection.edges.push_back({atom.b, atom.a, directed.atomic_edge});
    } else {
      selection.edges.push_back({atom.a, atom.b, directed.atomic_edge});
    }
  }
  return selection;
}

}  // namespace cutpoly::internal

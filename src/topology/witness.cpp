#include "internal.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

namespace cutpoly::internal {
namespace {

bool pointLessRational(const RationalPoint& lhs, const RationalPoint& rhs) {
  if (lhs.x != rhs.x) return lhs.x < rhs.x;
  return lhs.y < rhs.y;
}

RationalPoint intPointToRational(const IntPoint& point) {
  return {Rational(point.x), Rational(point.y)};
}

// Exact parameter t such that contact == a + t * (b - a).
Rational contactParameter(const IntPoint& a, const IntPoint& b,
                          const RationalPoint& contact) {
  const BigInt dx = BigInt(b.x) - BigInt(a.x);
  const BigInt dy = BigInt(b.y) - BigInt(a.y);
  const Rational origin_x = Rational(BigInt(a.x), BigInt(1));
  const Rational origin_y = Rational(BigInt(a.y), BigInt(1));
  if (dx != 0) {
    return (contact.x - origin_x) / Rational(dx, BigInt(1));
  }
  return (contact.y - origin_y) / Rational(dy, BigInt(1));
}

// Direction-independent coordinate key for an original edge, so equivalent
// edges compare equal even when ring vertex order is rotated or reversed.
std::string canonicalEdgeKey(const IntPoint& a, const IntPoint& b) {
  const RationalPoint ra = intPointToRational(a);
  const RationalPoint rb = intPointToRational(b);
  if (pointLessRational(rb, ra)) return pointKey(rb) + "|" + pointKey(ra);
  return pointKey(ra) + "|" + pointKey(rb);
}

bool edgeSurvivesAtContact(const NodingResult& noding, std::size_t source_id,
                           const RationalPoint& contact,
                           const std::set<std::size_t>& selected_atoms) {
  for (std::size_t atom_index = 0; atom_index < noding.edges.size();
       ++atom_index) {
    const AtomicEdge& atom = noding.edges[atom_index];
    if (!atom.source_segments.contains(source_id)) continue;
    if ((atom.a == contact || atom.b == contact) &&
        selected_atoms.contains(atom_index)) {
      return true;
    }
  }
  return false;
}

SourceEdgeRef makeSourceEdgeRef(const SourceSegment& source,
                                const RationalPoint& contact,
                                bool survives_at_contact) {
  SourceEdgeRef ref;
  ref.layer = source.layer;
  ref.ring = source.ring;
  ref.edge = source.edge;
  ref.a = source.a;
  ref.b = source.b;
  ref.contact_t = contactParameter(source.a, source.b, contact);
  const RationalPoint start = intPointToRational(source.a);
  const RationalPoint finish = intPointToRational(source.b);
  ref.contact_at_a = (contact == start);
  ref.contact_at_b = (contact == finish);
  ref.contact_interior = !ref.contact_at_a && !ref.contact_at_b;
  ref.survives_at_contact = survives_at_contact;
  return ref;
}

}  // namespace

bool locateOnResultRings(const std::vector<OutputRing>& rings,
                         const RationalPoint& point, ResultEdgeRef* reference) {
  for (std::size_t ring_index = 0; ring_index < rings.size(); ++ring_index) {
    const std::vector<RationalPoint>& points = rings[ring_index].points;
    for (std::size_t edge_index = 0; edge_index < points.size(); ++edge_index) {
      const RationalPoint& a = points[edge_index];
      const RationalPoint& b = points[(edge_index + 1) % points.size()];
      // Exact predicate: the point may sit in the interior of a normalized
      // edge whose collinear contact vertex was removed.
      if (pointOnSegment(point, a, b)) {
        if (reference != nullptr) {
          *reference = ResultEdgeRef{ring_index, edge_index};
        }
        return true;
      }
    }
  }
  return false;
}

std::vector<TContactWitness> buildTContactWitnesses(
    const NodingResult& noding, const SelectionResult& selection,
    const std::vector<OutputRing>& rings) {
  std::set<std::size_t> selected_atoms;
  for (const DirectedEdge& edge : selection.edges) {
    selected_atoms.insert(edge.atomic_edge);
  }

  std::vector<TContactWitness> witnesses;
  witnesses.reserve(noding.t_observations.size());
  for (const TContactObservation& observation : noding.t_observations) {
    const SourceSegment& hit_source = noding.sources[observation.hit_source];
    const SourceSegment& terminating_source =
        noding.sources[observation.terminating_source];

    TContactWitness witness;
    witness.point = observation.point;
    witness.hit_edge = makeSourceEdgeRef(
        hit_source, observation.point,
        edgeSurvivesAtContact(noding, hit_source.id, observation.point,
                              selected_atoms));
    witness.terminating_edge = makeSourceEdgeRef(
        terminating_source, observation.point,
        edgeSurvivesAtContact(noding, terminating_source.id, observation.point,
                              selected_atoms));

    ResultEdgeRef result_reference;
    witness.on_result_edge =
        locateOnResultRings(rings, observation.point, &result_reference);
    if (witness.on_result_edge) witness.result_edge = result_reference;

    witness.key = "T@" + pointKey(observation.point) + "@H:" +
                  canonicalEdgeKey(hit_source.a, hit_source.b) + "@T:" +
                  canonicalEdgeKey(terminating_source.a,
                                    terminating_source.b);
    witnesses.push_back(std::move(witness));
  }

  // Canonical content order: independent of source enumeration, layer order,
  // ring rotation and vertex reversal.
  std::sort(witnesses.begin(), witnesses.end(),
            [](const TContactWitness& lhs, const TContactWitness& rhs) {
              if (lhs.key != rhs.key) return lhs.key < rhs.key;
              if (lhs.hit_edge.layer != rhs.hit_edge.layer)
                return lhs.hit_edge.layer < rhs.hit_edge.layer;
              if (lhs.hit_edge.ring != rhs.hit_edge.ring)
                return lhs.hit_edge.ring < rhs.hit_edge.ring;
              if (lhs.hit_edge.edge != rhs.hit_edge.edge)
                return lhs.hit_edge.edge < rhs.hit_edge.edge;
              if (lhs.terminating_edge.layer != rhs.terminating_edge.layer)
                return lhs.terminating_edge.layer < rhs.terminating_edge.layer;
              if (lhs.terminating_edge.ring != rhs.terminating_edge.ring)
                return lhs.terminating_edge.ring < rhs.terminating_edge.ring;
              return lhs.terminating_edge.edge < rhs.terminating_edge.edge;
            });
  return witnesses;
}

}  // namespace cutpoly::internal

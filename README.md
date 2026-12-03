# CutPoly

CutPoly is a C++20 polygon-overlay kernel for signed 64-bit integer input. It nodes proper crossings, endpoint contacts, T junctions, and collinear overlaps with exact rational coordinates, then selects and stitches result boundaries for union, intersection, difference, and xor. Subject and clip layers independently support even-odd and non-zero fill rules.

The product exposes a library API and one JSON command. It deliberately has no drawing UI: observable results are canonical rings, exact coordinates, parent-hole relationships, contact classes, area values, phase receipts, and verification findings.

## Build and run

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure
./build/cutpoly overlay samples/overlap.json
./build/cutpoly validate samples/self-intersection.json
./build/cutpoly inspect samples/overlap.json --point 3 2
./build/cutpoly convert samples/legacy-v1.cut /tmp/cutpoly-v2.json
./build/cutpoly benchmark 24
```

## JSON request

`subject` and `clip` contain `fill_rule` (`even_odd` or `non_zero`) and `rings`. A ring is an array of `[x,y]` signed integers. `operation` is `union`, `intersection`, `difference`, or `xor`.

```json
{
  "operation": "intersection",
  "subject": {"fill_rule": "even_odd", "rings": [[[0,0],[6,0],[6,5],[0,5]]]},
  "clip": {"fill_rule": "non_zero", "rings": [[[3,-1],[8,-1],[8,3],[3,3]]]}
}
```

Every output point has a decimal pair for ordinary consumers and an exact canonical `numerator/denominator` pair. Canonical ring order is stable across rotated or reversed equivalent inputs. Validation is intentionally independent of the production edge selector: it checks ring topology and exact signed area, boolean area identities where applicable, and an adaptive exact-rational coverage reference.

## Adaptive independent verification

A fixed-resolution sampling grid can miss a narrow overlap band that falls between sample points and treats boundary cells as noise. The verifier therefore uses an adaptive quadtree oracle instead:

- The bounding box is split into root cells, and a cell is *uniform* when no boundary edge crosses its open interior; its whole area is adjudicated from one exact dyadic center point.
- A boundary cell keeps subdividing. A leaf whose crossing edges all share one supporting line is resolved exactly by Sutherland–Hodgman half-plane clipping, classifying each clipped piece from a single point. Only leaves containing a true vertex or crossing (a finite set) keep splitting.
- Every predicate uses exact rational arithmetic — point-in-polygon winding, segment/cell intersection, and clipped-piece area. A shared horizontal sweep classifier precomputes each distinct probe row once, so point queries are logarithmic rather than a full edge scan.
- Points the oracle cannot adjudicate (on a boundary, or a vertex leaf that reaches the depth/cell budget) are explicitly skipped and counted. They contribute to a strict coverage **upper bound**; adjudicated interior contributes the **lower bound**. The bounds are exact rationals until the final conversion.
- The verdict is `confirmed`, `refuted`, or `inconclusive`. Any definite point disagreement, or an exact engine area outside the bounds, refutes the output. If unadjudicated cells remain beyond a tight relative-area tolerance the result is `inconclusive` — never silently passed — and the CLI exits non-zero. The engine's exact rational area remains the final reference and must lie inside the accumulated bounds.

Resource limits (root resolution, maximum subdivision depth, cell budget) bound the work; exhausting them yields an honest `inconclusive` verdict with the surviving coverage gap reported, rather than a false confirmation.

## Snapshot formats

The line-oriented `CUTPOLY-V1` sample represents the old integer-only, even-odd format and is produced by the retained v1 writer. `convert` migrates it to the v2 JSON request without converting coordinates through floating point. V2 result snapshots carry exact rational coordinates, hole parents, operation/fill metadata, phase receipts, and a deterministic content digest.

## Recovery and diagnostics

The engine emits `parsed`, `noded`, `selected`, and `normalized` receipts. A caller may persist the request and the last complete receipt, then replay safely; canonical output and digest must match a one-shot run. `CUTPOLY_FAIL_AFTER` accepts one of those phase names and returns a controlled interruption after the receipt is materialized. It is a normal diagnostic seam; author-only crash orchestration and expected answers live outside this source tree.

The implementation is designed for exact topology on moderate inputs. The baseline candidate search is quadratic; the benchmark reports candidate pairs and is the starting point for a future sweep index without weakening correctness.

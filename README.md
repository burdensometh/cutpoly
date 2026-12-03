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
# Split one request along x=6 into two adjacent rectangular pieces, then
# stitch the independently computed piece overlays back into one map:
./build/cutpoly split samples/stitch-scene.json x 6 /tmp/stitch-job.json
./build/cutpoly stitch /tmp/stitch-job.json > /tmp/stitched.json
```

## Piece stitching (split-map reassembly)

A map editor may split one wide extent into two or more adjacent rectangular
cut pieces, run the overlay kernel on each piece independently, and reassemble
the piece results. The `stitch` command and the `cutpoly::stitchPieces` API
implement that reassembly with exact rational arithmetic.

A stitch job names each piece (`id`, axis-aligned `domain` rectangle in the
shared global frame, the `request` used for the piece, and optionally the
precomputed `result` snapshot) and each manual cut **seam** (`id` stable
identity from the cutting step, the two piece ids, and the seam endpoints).
The seam must be axis aligned and must equal the shared edge of the two
declared domains; piece domains must have disjoint interiors; all pieces must
agree on operation and fill rules. Any violation throws
`std::invalid_argument` (CLI exit code 1) and the job is rejected.

Stitching rules, evaluated per exact atomic interval of every seam:

* **Both sides carry a boundary on the interval** → the matching seam
  segments cancel as internal cut edges. Segmentation is matched by geometric
  interval, not by edge equality, so one side splitting a seam into several
  segments (including a very short fragment) leaves no short residual edge;
  collinear split vertices are removed during canonicalization.
* **Only one side carries a boundary** → that directed seam segment is kept as
  a real boundary of the reassembled map.
* **Neither side reaches the seam** (e.g. a hole opens onto the cut) → no seam
  edge is emitted; the neighboring chains join across the cut and rings that
  cross a seam (shells and holes) are rejoined and re-parented globally.

The surviving directed edges are assembled with the kernel's canonical
boundary stitcher and `normalize` pipeline, so the result is the same
canonical ring set (exact area and boundaries) as a one-shot overlay over the
unsplit extent. When the job carries `original_request`, the report includes
`equivalence` (`area_match`, `digest_match`, `rings_match`) and an
independent `verification` report; the CLI exits with code 3 when those
checks fail.

`cutpoly split <request.json> <x|y> <cut> [job.json]` derives the two
half-extent domains from the request bounding box, clips every integer ring to
each half (axis-aligned cut data; a non-integer cut intersection is reported
instead of losing precision), and writes a ready-to-run stitch job whose
pieces compute their overlays inside `stitch`. `samples/stitch-scene.json` is a
12×12 difference scene with a central hole crossed by the x=6 cut;
`samples/stitch-job.json` is the generated two-piece job. The
`tests/stitch_cli_smoke.sh` CTest covers the CLI workflow and rejection.

The C++ API is declared in `cutpoly/engine.hpp` (and re-exported by
`cutpoly/stitch.hpp`): `cutpoly::StitchJob`, `cutpoly::PieceSpec`,
`cutpoly::SeamSpec`, `cutpoly::StitchReport`, `cutpoly::stitchPieces`,
`Engine::stitchPieces`, `cutpoly::splitRequestAxis`,
`cutpoly::stitchJobFromSplit`, and the JSON helpers
`stitchJobFromJson`/`stitchJobToJson`/`stitchReportToJson`/`resultFromJson`.

## JSON request

`subject` and `clip` contain `fill_rule` (`even_odd` or `non_zero`) and `rings`. A ring is an array of `[x,y]` signed integers. `operation` is `union`, `intersection`, `difference`, or `xor`.

```json
{
  "operation": "intersection",
  "subject": {"fill_rule": "even_odd", "rings": [[[0,0],[6,0],[6,5],[0,5]]]},
  "clip": {"fill_rule": "non_zero", "rings": [[[3,-1],[8,-1],[8,3],[3,3]]]}
}
```

Every output point has a decimal pair for ordinary consumers and an exact canonical `numerator/denominator` pair. Canonical ring order is stable across rotated or reversed equivalent inputs. Validation is intentionally independent of the production edge selector: it checks ring topology and exact signed area, boolean area identities where applicable, and a bounded cell-sampling reference.

## Snapshot formats

The line-oriented `CUTPOLY-V1` sample represents the old integer-only, even-odd format and is produced by the retained v1 writer. `convert` migrates it to the v2 JSON request without converting coordinates through floating point. V2 result snapshots carry exact rational coordinates, hole parents, operation/fill metadata, phase receipts, and a deterministic content digest.

## Recovery and diagnostics

The engine emits `parsed`, `noded`, `selected`, and `normalized` receipts. A caller may persist the request and the last complete receipt, then replay safely; canonical output and digest must match a one-shot run. `CUTPOLY_FAIL_AFTER` accepts one of those phase names and returns a controlled interruption after the receipt is materialized. It is a normal diagnostic seam; author-only crash orchestration and expected answers live outside this source tree.

The implementation is designed for exact topology on moderate inputs. The baseline candidate search is quadratic; the benchmark reports candidate pairs and is the starting point for a future sweep index without weakening correctness.

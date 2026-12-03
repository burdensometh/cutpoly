# CutPoly

CutPoly is a C++20 polygon-overlay kernel for signed 64-bit integer input. It nodes proper crossings, endpoint contacts, T junctions, and collinear overlaps with exact rational coordinates, then selects and stitches result boundaries for union, intersection, difference, and xor. Subject and clip layers independently support even-odd and non-zero fill rules.

The product exposes a library API and one JSON command. It deliberately has no drawing UI: observable results are canonical rings, exact coordinates, parent-hole relationships, contact classes, area values, phase receipts, and verification findings.

## Build and run

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure
./build/cutpoly overlay samples/overlap.json
./build/cutpoly checkpoint samples/overlap.json /tmp/overlap.cps
./build/cutpoly resume /tmp/overlap.cps samples/overlap.json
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

Every output point has a decimal pair for ordinary consumers and an exact canonical `numerator/denominator` pair. Canonical ring order is stable across rotated or reversed equivalent inputs. Validation is intentionally independent of the production edge selector: it checks ring topology and exact signed area, boolean area identities where applicable, and a bounded cell-sampling reference.

## Snapshot formats

The line-oriented `CUTPOLY-V1` sample represents the old integer-only, even-odd format and is produced by the retained v1 writer. `convert` migrates it to the v2 JSON request without converting coordinates through floating point. V2 result snapshots carry exact rational coordinates, hole parents, operation/fill metadata, phase receipts, and a deterministic content digest.

## Recovery and diagnostics

The engine emits `parsed`, `noded`, `selected`, and `normalized` receipts. A caller may persist the request and the last complete receipt, then replay safely; canonical output and digest must match a one-shot run. `CUTPOLY_FAIL_AFTER` accepts one of those phase names and returns a controlled interruption after the receipt is materialized. It is a normal diagnostic seam; author-only crash orchestration and expected answers live outside this source tree.

### Resumable stage snapshots

A plain replay that re-runs the noder could silently produce a different atomic-edge set than the interrupted run. To prevent that, `checkpoint` writes a complete `CUTPOLY-SNAPSHOT-V1` receipt at the `noded` or `selected` interruption point (`parsed` and `normalized` have no resumable state and write nothing). The receipt commits, together and atomically in one checksummed file:

- the exact rational **nodes** produced by noding;
- every **atomic edge** with its original source-segment provenance and layer mask, so the edge set is reloaded rather than recomputed;
- the **two layer fill rules** and the full **request summary** (compact canonical JSON plus its FNV1a digest);
- the phase name, source segments, contacts, statistics and the receipt chain.

`resume <snapshot> [request.json]` only recovers from a *complete* receipt. Loading refuses (exit 1) when the file is missing or empty, the magic or a section is absent, the section counts disagree, a cross-reference is out of bounds, or the final checksum does not match — truncation and any byte-level tampering are therefore detected. After loading, the embedded request is re-parsed and its canonical re-encoding must hash to the stored digest, and the committed fill rules must agree. When a request file is supplied it must equal the embedded summary field for field; reusing an old request's receipt for a new request is rejected. The resumed output, including digest and receipts, is byte-identical to a one-shot run of the same request.

The implementation is designed for exact topology on moderate inputs. The baseline candidate search is quadratic; the benchmark reports candidate pairs and is the starting point for a future sweep index without weakening correctness.

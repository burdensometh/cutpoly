# CutPoly

CutPoly is a C++20 polygon-overlay kernel for signed 64-bit integer input. It nodes proper crossings, endpoint contacts, T junctions, and collinear overlaps with exact rational coordinates, then selects and stitches result boundaries for union, intersection, difference, and xor. Subject and clip layers independently support even-odd and non-zero fill rules.

The product exposes a library API and one JSON command. It deliberately has no drawing UI: observable results are canonical rings, exact coordinates, parent-hole relationships, contact classes, area values, phase receipts, and verification findings.

## Build and run

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure
./build/cutpoly overlay samples/overlap.json
./build/cutpoly reopen result.json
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

## Reopening saved results

`reopen` (and the library call `resultFromJson`) rebuilds a `Result` directly from a persisted v2 result snapshot without replaying the original request, so no noding or overlay work runs again. Recovery is all-or-nothing: any inconsistency throws and the caller never receives a partially rebuilt result.

- The exact `numerator/denominator` strings are the only source of geometry. They must be canonical (optional sign, no leading zeroes, positive denominator, fully reduced); decimals, exponents, zero denominators, and truncation are rejected. `decimal` pairs are checked only for structural presence and never participate in recovery — a lying decimal is ignored, a missing or malformed exact fraction is fatal.
- Each ring must have at least three distinct vertices, no collinear or repeated points, and a canonical first vertex. Its recomputed exact signed double area must equal the stored field, and the sign must match the hole flag (shells counter-clockwise, holes clockwise).
- Hole parents must resolve to a shell in the same snapshot, geometrically contain the hole, and be the smallest such shell exactly as normalization assigns. Shells may not carry a parent and holes must have one.
- Operation and both fill rules must be recognized, the four phase receipts must be present in order, and `statistics.output_rings` must match the ring count. Contacts are recovered from their exact points and reject unknown kinds or bad fractions.
- After every structural check passes, the deterministic digest is recomputed from the recovered geometry and compared with the stored digest. A reopened snapshot therefore re-encodes to the same canonical bytes as a one-shot run; any tampered byte fails before the result is returned.

## Recovery and diagnostics

The engine emits `parsed`, `noded`, `selected`, and `normalized` receipts. A caller may persist the request and the last complete receipt, then replay safely; canonical output and digest must match a one-shot run. `CUTPOLY_FAIL_AFTER` accepts one of those phase names and returns a controlled interruption after the receipt is materialized. It is a normal diagnostic seam; author-only crash orchestration and expected answers live outside this source tree.

The implementation is designed for exact topology on moderate inputs. The baseline candidate search is quadratic; the benchmark reports candidate pairs and is the starting point for a future sweep index without weakening correctness.

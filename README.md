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

Every output point has a decimal pair for ordinary consumers and an exact canonical `numerator/denominator` pair. Canonical ring order is stable across rotated or reversed equivalent inputs. Validation is intentionally independent of the production edge selector: it checks ring topology and exact signed area, boolean area identities where applicable, and a bounded cell-sampling reference.

## Snapshot formats

The line-oriented `CUTPOLY-V1` sample represents the old integer-only, even-odd format and is produced by the retained v1 writer. `convert` migrates it to the v2 JSON request without converting coordinates through floating point. V2 result snapshots carry exact rational coordinates, hole parents, operation/fill metadata, phase receipts, and a deterministic content digest.

### Migration contract (`cutpoly convert`)

- **Exact integers**: every coordinate is parsed with a signed 64-bit integer parser (`std::from_chars`); values outside `int64_t` reject the whole snapshot. Coordinates above `2^53` are emitted as full decimal integers, never as floating-point or scientific notation.
- **Original semantics**: the v1 format has no fill-rule field, so both layers are migrated with the original `even_odd` rule explicitly recorded.
- **Stable identity**: the request is serialized once as compact canonical JSON. That exact byte string is what gets written, and the reported `digest` is its FNV-1a-64 hash, so re-hashing the output file reproduces the digest verbatim. A `<output>.digest` sidecar carries the same value. Re-running `convert` on the same input always yields byte-identical output and the same digest.
- **Whole-file rejection**: a bad record, an out-of-range integer, a missing section, or any layer-order violation (the fixed order is header → `operation` → `layer subject` → `layer clip`, each appearing at most once) rejects the entire snapshot with a line-numbered diagnostic. No output or sidecar is created.
- **No destructive writes**: conversion never modifies or overwrites the input file (a path equal to the input or its digest sidecar is refused). Outputs are staged on a temporary file and atomically renamed into place, so a pre-existing destination is left untouched on failure.

## Recovery and diagnostics

The engine emits `parsed`, `noded`, `selected`, and `normalized` receipts. A caller may persist the request and the last complete receipt, then replay safely; canonical output and digest must match a one-shot run. `CUTPOLY_FAIL_AFTER` accepts one of those phase names and returns a controlled interruption after the receipt is materialized. It is a normal diagnostic seam; author-only crash orchestration and expected answers live outside this source tree.

The implementation is designed for exact topology on moderate inputs. The baseline candidate search is quadratic; the benchmark reports candidate pairs and is the starting point for a future sweep index without weakening correctness.

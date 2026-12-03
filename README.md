# CutPoly

CutPoly is a C++20 polygon-overlay kernel for signed 64-bit integer input. It nodes proper crossings, endpoint contacts, T junctions, and collinear overlaps with exact rational coordinates, then selects and stitches result boundaries for union, intersection, difference, and xor.

Each layer holds one or more independently imported **blocks**. Every block carries its own fill rule (`even_odd`, `non_zero`, `positive`, or `negative`), and the layer covers the union of its blocks' coverages: a hole inside one block never subtracts area that another block already covers. Subject and clip layers are evaluated independently and then combined by the boolean operation.

The product exposes a library API and one JSON command. It deliberately has no drawing UI: observable results are canonical rings, exact coordinates, parent-hole relationships, contact classes, area values, phase receipts, and verification findings.

## Build and run

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure
./build/cutpoly overlay samples/overlap.json
./build/cutpoly overlay samples/blocks.json
./build/cutpoly validate samples/self-intersection.json
./build/cutpoly inspect samples/blocks.json --point 6 4
./build/cutpoly convert samples/legacy-v1.cut /tmp/cutpoly-v2.json
./build/cutpoly benchmark 24
```

## JSON request

`subject` and `clip` are layers. A layer is either a single block — `fill_rule` (`even_odd`, `non_zero`, `positive`, or `negative`) plus `rings` — or a `blocks` array of such objects. A ring is an array of `[x,y]` signed integers. Mixing `blocks` with top-level `fill_rule`/`rings` in one layer is rejected. `operation` is `union`, `intersection`, `difference`, or `xor`.

```json
{
  "operation": "intersection",
  "subject": {"fill_rule": "even_odd", "rings": [[[0,0],[6,0],[6,5],[0,5]]]},
  "clip": {"fill_rule": "non_zero", "rings": [[[3,-1],[8,-1],[8,3],[3,3]]]}
}
```

A multi-block layer takes the union of its blocks, each classified by its own rule:

```json
{
  "operation": "union",
  "subject": {
    "blocks": [
      {"fill_rule": "even_odd", "rings": [[[0,0],[12,0],[12,12],[0,12]], [[4,4],[8,4],[8,8],[4,8]]]},
      {"fill_rule": "non_zero", "rings": [[[4,4],[8,4],[8,8],[4,8]]]}
    ]
  },
  "clip": {"fill_rule": "even_odd", "rings": []}
}
```

Every output point has a decimal pair for ordinary consumers and an exact canonical `numerator/denominator` pair. Canonical ring order is stable across rotated or reversed equivalent inputs. Validation is intentionally independent of the production edge selector: it checks ring topology and exact signed area, boolean area identities where applicable, and a bounded cell-sampling reference.

## Point queries

`inspect` classifies an exact point against the union coverage of each layer. Alongside the inside flags it reports `on_subject_boundary`/`on_clip_boundary` for edges of the layer's true outer boundary (covered on exactly one side) and `on_subject_internal_edge`/`on_clip_internal_edge` for block edges whose neighbourhood is covered on both sides — edges a sibling block covers, which are not part of the layer's outer boundary.

## Snapshot formats

The line-oriented `CUTPOLY-V1` sample represents the old integer-only, even-odd, single-block format and is produced by the retained v1 writer. `convert` migrates it to the v2 JSON request without converting coordinates through floating point. V2 result snapshots carry exact rational coordinates, hole parents, operation/fill metadata, phase receipts, and a deterministic content digest.

V2 requests accept both layer shapes. Single-block (and empty) layers serialize in the legacy `fill_rule`/`rings` shape, so old single-block files reopen with the original coverage and digests; layers with several blocks serialize as a `blocks` array, and mixed fill rules survive a save/reopen roundtrip. The v1 writer only accepts single-block even-odd layers.

## Recovery and diagnostics

The engine emits `parsed`, `noded`, `selected`, and `normalized` receipts. A caller may persist the request and the last complete receipt, then replay safely; canonical output and digest must match a one-shot run. `CUTPOLY_FAIL_AFTER` accepts one of those phase names and returns a controlled interruption after the receipt is materialized. It is a normal diagnostic seam; author-only crash orchestration and expected answers live outside this source tree.

The implementation is designed for exact topology on moderate inputs. The baseline candidate search is quadratic; the benchmark reports candidate pairs and is the starting point for a future sweep index without weakening correctness.

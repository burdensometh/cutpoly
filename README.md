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
./build/cutpoly witness samples/t-junction.json --point 4 0
./build/cutpoly overlay samples/t-junction.json > /tmp/t.result.json
./build/cutpoly witness /tmp/t.result.json --point 4 0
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

## T-contact witnesses

A T-junction is classified by geometry alone: one original edge contains the contact in its strict interior (the **hit edge**), while a different original edge ends at the same exact point (the **terminating edge**). Two endpoints meeting is `endpoint_touch`, never a T; two interiors crossing is `proper_crossing`; collinear overlap stays `collinear_overlap`. Role assignment uses exact parameter comparisons and is independent of pair enumeration, layer order, ring rotation, and vertex reversal.

Every `overlay` result carries a canonical `t_witnesses` array (also emitted under the short `witnesses` alias). Each witness contains:

- `point`: the exact contact coordinate as canonical `["numerator","denominator"]` strings;
- `hit_edge` / `terminating_edge`: the resolved original edge with `layer` (`0` subject / `1` clip), `layer_name`, `ring`, `edge`, the verbatim integer endpoints `a`/`b`, the exact `contact_t` parameter (`point = a + t*(b-a)`), `contact_at` (`a`, `b`, or `interior`), and `survives_at_contact` (whether a selected noded atom of that edge meets the point);
- `on_result_edge` plus `result_ring`/`result_edge`: an exact predicate test of the contact against the **normalized** output rings. The contact may have been removed as a collinear vertex by ring normalization; the test still finds it inside the surviving straight result edge. When the relevant input edges were canceled by the operation (for example a touch-only intersection with no area), `on_result_edge` is `false` and `result_*` is `null`.

The witness is part of the result snapshot, so it can be queried in a fresh process after reopening the saved overlay document:

```bash
cutpoly witness result.json                 # list every T witness
cutpoly witness result.json --point 4 0     # exact query (integers, decimals, or 2/5)
cutpoly inspect result.json --point 4 0     # result-aware inspect returns the same envelope
```

`inspect <request.json> --point x y` keeps its original point-location answer and additionally embeds the exact T witnesses at the queried point. The library equivalent is `Engine::inspectTContacts(request, RationalPoint)` and `findTContactWitnesses(result, point)`; `resultFromJson` round-trips the full snapshot including witnesses. `samples/t-junction.json` exercises a T whose contacts are removed from the normalized ring vertices under difference but remain on the visible straight result edge, and are fully canceled under intersection.

## Snapshot formats

The line-oriented `CUTPOLY-V1` sample represents the old integer-only, even-odd format and is produced by the retained v1 writer. `convert` migrates it to the v2 JSON request without converting coordinates through floating point. V2 result snapshots carry exact rational coordinates, hole parents, operation/fill metadata, phase receipts, and a deterministic content digest.

## Recovery and diagnostics

The engine emits `parsed`, `noded`, `selected`, and `normalized` receipts. A caller may persist the request and the last complete receipt, then replay safely; canonical output and digest must match a one-shot run. `CUTPOLY_FAIL_AFTER` accepts one of those phase names and returns a controlled interruption after the receipt is materialized. It is a normal diagnostic seam; author-only crash orchestration and expected answers live outside this source tree.

The implementation is designed for exact topology on moderate inputs. The baseline candidate search is quadratic; the benchmark reports candidate pairs and is the starting point for a future sweep index without weakening correctness.

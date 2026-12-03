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
./build/cutpoly explain samples/projection/crossings-b.json
./build/cutpoly overlay samples/projection/crossings-b.json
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

## Coordinate projection between layers

The two layers may be authored in different units and origins. A request may carry an exact rational affine projection that maps **one** layer into the coordinate system of the other before noding and overlay:

```
target = scale * source + translate
```

The shared **target coordinate frame** is the native frame of the layer that is not projected. All projection arithmetic and every intersection, contact and point predicate run on canonical `cpp_int` rationals — there is no float rounding anywhere in the geometry path, so a near-but-distinct edge can never be snapped into a contact, and an exact projected coincidence or crossing is preserved bit-for-bit as a rational witness.

The canonical request block is top-level `projection`:

```json
"projection": {
  "layer": "clip",
  "scale": "1/2",
  "translate": {"x": "1", "y": "1"}
}
```

- `layer` (alias `source`/`source_layer`/`from`) names the layer being projected: `subject` or `clip` (also accepted as `0`/`1`). With no layer name, `clip` is projected onto `subject`. A destination may instead be named with `onto`/`target`; the source is then the other layer.
- `scale` is a non-zero rational ratio. Accepted spellings: a JSON integer (`2`), a fraction string (`"3/2"`), an exact decimal/exponent string (`"0.5"`, `"1e-3"`), a raw JSON decimal number, a `[numerator, denominator]` array (`[3, 2]`), or an object (`{"numerator": 3, "denominator": 2}` with `num`/`den` aliases).
- `translate` is an `[x, y]` array of rational values or an `{"x": ..., "y": ...}` object (aliases `translation`/`offset`/`shift`; flat `translate_x`/`translate_y` also work). Translation components use the same rational spellings as `scale`.
- The block may also be nested inside a layer object (`"clip": { ..., "projection": { ... } }`), in which case that layer is the source. A top-level block and a nested block, or projections on both layers, are rejected. The top-level key `transform` (and `coordinate_transform`) is accepted as an alias of `projection`.
- A **zero scale rejects the entire request** with `std::invalid_argument` (CLI exit status 1, `cutpoly: projection scale must be a non-zero rational ratio`); no result is produced. Negative (reflection) and other non-zero rational scales are supported.
- When no projection is present, the engine uses the original integer coordinates unchanged; the baseline digests and outputs are byte-for-byte the pre-projection behavior.

Coordinates reported by `overlay` — result rings and `contacts` witnesses — are in the target frame. `inspect --point x y` parses the point as an exact rational token and evaluates both layers in that same target frame; its JSON now includes `point_exact`, `"coordinate_frame":"target"`, and the applied `projection` descriptor. The long-double `Engine::inspect(Request, long double, long double)` overload speaks the same target frame. The `overlay` CLI also accepts optional flags for ad-hoc projections on a plain request: `--project subject|clip`, `--scale n/d`, `--translate x,y`.

## Explaining and replaying a projection

The request JSON persists the full projection, so reopening the request file and running `overlay` (or `validate`/`inspect`) reproduces the same target-frame result and digest. Every `resultToJson` document carries a `"projection"` object with `"active"`, `source_layer`, `target_layer`, the exact `scale` string and numerator/denominator object, and the exact translation components; an unprojected result carries `"active":false`. The `cutpoly explain <request.json>` command prints a human-readable summary plus that descriptor, so a reopened artifact can always state which projection (if any) produced its result. The digest payload includes the canonical projection descriptor for projected requests, while unprojected digests are unchanged.

## Snapshot formats

The line-oriented `CUTPOLY-V1` sample represents the old integer-only, even-odd format and is produced by the retained v1 writer. `convert` migrates it to the v2 JSON request without converting coordinates through floating point. V2 result snapshots carry exact rational coordinates, hole parents, operation/fill metadata, phase receipts, and a deterministic content digest.

## Recovery and diagnostics

The engine emits `parsed`, `noded`, `selected`, and `normalized` receipts. A caller may persist the request and the last complete receipt, then replay safely; canonical output and digest must match a one-shot run. `CUTPOLY_FAIL_AFTER` accepts one of those phase names and returns a controlled interruption after the receipt is materialized. It is a normal diagnostic seam; author-only crash orchestration and expected answers live outside this source tree.

The implementation is designed for exact topology on moderate inputs. The baseline candidate search is quadratic; the benchmark reports candidate pairs and is the starting point for a future sweep index without weakening correctness.

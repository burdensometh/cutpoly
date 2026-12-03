#!/usr/bin/env bash
# End-to-end CLI scenarios for the rational cross-layer projection feature.
# Usage: projection_cli_test.sh <cutpoly-binary> <samples/projection-dir>
set -u

BIN="$1"
SAMPLES="$2"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
FAIL=0

note_fail() { echo "CLI PROJECTION TEST FAIL: $*" >&2; FAIL=1; }

run_python_assertions() {
  local script="$1"
  shift
  python3 - "$@" <<PY
import json, sys
$script
PY
  if [ $? -ne 0 ]; then note_fail "python assertions in $script"; fi
}

# 1. Exact rational crossings produced by a 1/2 scale + (1,1) translation.
"$BIN" overlay "$SAMPLES/crossings-b.json" > "$TMP/b.json" 2>"$TMP/b.err"
if [ $? -ne 0 ]; then
  note_fail "crossings-b overlay exited non-zero: $(cat "$TMP/b.err")"
else
  run_python_assertions '
d = json.load(open(sys.argv[1]))
p = d["projection"]
assert p["active"] is True, p
assert p["source_layer"] == "clip", p
assert p["target_layer"] == "subject", p
assert p["scale"] == "1/2", p["scale"]
assert p["translate"] == ["1", "1"], p["translate"]
ring_points = {(q["exact"][0], q["exact"][1]) for r in d["rings"] for q in r["points"]}
for expected in [("0","2"), ("2/3","0"), ("3/2","0"), ("4","5"), ("0","5")]:
    assert expected in ring_points, (expected, ring_points)
contacts = {(c["kind"], c["point"][0], c["point"][1]) for c in d["contacts"]}
for expected in [("proper_crossing","0","2"), ("proper_crossing","2/3","0"),
                 ("proper_crossing","3/2","0"), ("proper_crossing","0","5")]:
    assert expected in contacts, (expected, contacts)
assert d["rings"][0]["signed_double_area"] == "157/6", d["rings"][0]["signed_double_area"]
print("crossings-b: exact points, contacts and area ok")
' "$TMP/b.json"

  # Reopening/replaying the same request yields the identical digest.
  "$BIN" overlay "$SAMPLES/crossings-b.json" > "$TMP/b2.json" 2>/dev/null
  run_python_assertions '
a = json.load(open(sys.argv[1])); b = json.load(open(sys.argv[2]))
assert a["digest"] == b["digest"], (a["digest"], b["digest"])
print("crossings-b: replay digest stable")
' "$TMP/b.json" "$TMP/b2.json"

  "$BIN" explain "$SAMPLES/crossings-b.json" > "$TMP/explain.json" 2>"$TMP/explain.err"
  if [ $? -ne 0 ]; then
    note_fail "explain exited non-zero: $(cat "$TMP/explain.err")"
  else
    run_python_assertions '
d = json.load(open(sys.argv[1]))
assert "Projecting the clip layer into the subject" in d["summary"], d.get("summary")
assert d["projection"]["scale"] == "1/2"
print("explain: projection narrative ok")
' "$TMP/explain.json"
  fi
fi

# 2. inspect queries are interpreted in the same target frame as contacts.
"$BIN" inspect "$SAMPLES/crossings-b.json" --point 2 2 > "$TMP/inspect.json" 2>"$TMP/inspect.err"
if [ $? -ne 0 ]; then
  note_fail "inspect (2,2) failed: $(cat "$TMP/inspect.err")"
else
  run_python_assertions '
d = json.load(open(sys.argv[1]))
assert d["subject_inside"] is True and d["clip_inside"] is True, d
assert d["result_inside"] is True, d
assert d["on_subject_boundary"] is False and d["on_clip_boundary"] is False, d
assert d["coordinate_frame"] == "target", d
assert d["point_exact"] == ["2", "2"], d
assert d["projection"]["scale"] == "1/2", d["projection"]
print("inspect target-frame interior point ok")
' "$TMP/inspect.json"
fi

# A query exactly on a projected clip vertex reports the boundary witness.
"$BIN" inspect "$SAMPLES/crossings-b.json" --point 4 5 > "$TMP/inspect-v.json" 2>"$TMP/inspect-v.err"
if [ $? -ne 0 ]; then
  note_fail "inspect (4,5) failed: $(cat "$TMP/inspect-v.err")"
else
  run_python_assertions '
d = json.load(open(sys.argv[1]))
assert d["on_clip_boundary"] is True and d["on_subject_boundary"] is False, d
assert d["point_exact"] == ["4", "5"], d
print("inspect projected vertex boundary witness ok")
' "$TMP/inspect-v.json"
fi

"$BIN" inspect "$SAMPLES/crossings-b.json" --point 3/2 0 > "$TMP/inspect2.json" 2>"$TMP/inspect2.err"
if [ $? -ne 0 ]; then
  note_fail "inspect (3/2,0) failed: $(cat "$TMP/inspect2.err")"
else
  run_python_assertions '
d = json.load(open(sys.argv[1]))
assert d["on_subject_boundary"] is True and d["on_clip_boundary"] is True, d
assert d["point_exact"] == ["3/2", "0"], d
print("inspect rational crossing token ok")
' "$TMP/inspect2.json"
fi

# 3. A genuine 1/1000 gap must stay a non-contact under exact projection.
"$BIN" overlay "$SAMPLES/near-miss.json" > "$TMP/nm.json" 2>"$TMP/nm.err"
if [ $? -ne 0 ]; then
  note_fail "near-miss overlay failed: $(cat "$TMP/nm.err")"
else
  run_python_assertions '
d = json.load(open(sys.argv[1]))
assert d["contacts"] == [], d["contacts"]
assert len(d["rings"]) == 1, d["rings"]
assert d["rings"][0]["signed_double_area"] == "8", d["rings"][0]
exact = [q["exact"] for r in d["rings"] for q in r["points"]]
assert ["1/2", "1/1000"] in exact, exact
print("near-miss: no false contact, exact gap preserved")
' "$TMP/nm.json"
fi

# 4. Zero scale rejects the whole request on every relevant command.
if "$BIN" overlay "$SAMPLES/zero-scale.json" >"$TMP/z.json" 2>"$TMP/z.err"; then
  note_fail "zero-scale overlay must exit non-zero"
else
  if grep -qi "zero" "$TMP/z.err"; then
    echo "zero-scale overlay rejection message mentions zero"
  else
    note_fail "zero-scale error message should mention zero: $(cat "$TMP/z.err")"
  fi
fi
if "$BIN" inspect "$SAMPLES/zero-scale.json" --point 1 1 >/dev/null 2>"$TMP/zi.err"; then
  note_fail "zero-scale inspect must exit non-zero"
fi
if "$BIN" explain "$SAMPLES/zero-scale.json" >/dev/null 2>"$TMP/ze.err"; then
  note_fail "zero-scale explain must exit non-zero"
fi

# 5. Tolerant alias schema (transform/source/object rational/array offset).
"$BIN" overlay "$SAMPLES/alias-schema.json" > "$TMP/alias.json" 2>"$TMP/alias.err"
if [ $? -ne 0 ]; then
  note_fail "alias-schema overlay failed: $(cat "$TMP/alias.err")"
else
  run_python_assertions '
d = json.load(open(sys.argv[1]))
assert d["projection"]["source_layer"] == "clip", d["projection"]
assert d["projection"]["scale"] == "2/3", d["projection"]["scale"]
assert len(d["rings"]) == 1 and d["rings"][0]["signed_double_area"] == "4", d["rings"]
print("alias schema ok")
' "$TMP/alias.json"
fi

# 6. Rational scale that aligns a projected layer exactly with the target.
"$BIN" overlay "$SAMPLES/align-exact.json" > "$TMP/align.json" 2>"$TMP/align.err"
if [ $? -ne 0 ]; then
  note_fail "align-exact overlay failed: $(cat "$TMP/align.err")"
else
  run_python_assertions '
d = json.load(open(sys.argv[1]))
assert len(d["rings"]) == 1, d["rings"]
assert d["rings"][0]["signed_double_area"] == "200", d["rings"][0]
assert any(c["kind"] == "collinear_overlap" for c in d["contacts"]), d["contacts"]
print("exact alignment with rational scale ok")
' "$TMP/align.json"
fi

# 7. CLI flags can supply the projection on an otherwise plain request.
"$BIN" overlay "$SAMPLES/base-overlap.json" --project clip --scale 2 --translate 0,0 \
  > "$TMP/flags.json" 2>"$TMP/flags.err"
if [ $? -ne 0 ]; then
  note_fail "flag projection overlay failed: $(cat "$TMP/flags.err")"
else
  run_python_assertions '
d = json.load(open(sys.argv[1]))
assert d["projection"]["active"] is True, d["projection"]
assert d["projection"]["scale"] == "2", d["projection"]["scale"]
assert d["projection"]["source_layer"] == "clip"
print("cli projection flags ok")
' "$TMP/flags.json"
fi
if "$BIN" overlay "$SAMPLES/base-overlap.json" --scale 0 >/dev/null 2>"$TMP/fz.err"; then
  note_fail "--scale 0 flag must be rejected"
fi

# 8. Plain request without projection keeps the legacy output contract.
"$BIN" overlay "$SAMPLES/base-overlap.json" > "$TMP/base.json" 2>"$TMP/base.err"
if [ $? -ne 0 ]; then
  note_fail "base overlay failed: $(cat "$TMP/base.err")"
else
  run_python_assertions '
d = json.load(open(sys.argv[1]))
assert d["projection"]["active"] is False, d["projection"]
assert d["digest"] == "fnv1a64:e02364cff53f5b46", d["digest"]
print("no-projection baseline digest unchanged")
' "$TMP/base.json"
fi

if [ "$FAIL" -ne 0 ]; then
  echo "projection CLI scenario tests failed" >&2
  exit 1
fi
echo "all projection CLI scenario assertions passed"
exit 0

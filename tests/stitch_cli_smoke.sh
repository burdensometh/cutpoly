#!/usr/bin/env bash
# End-to-end CLI smoke test for the split-map stitching workflow.
# Usage: stitch_cli_smoke.sh <cutpoly-binary> <source-dir>
set -u

CUTPOLY="${1:?cutpoly binary path required}"
SOURCE_DIR="${2:?source directory required}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

failures=0
assert() {
  local description="$1"; shift
  if "$@" >"$WORK/cmd.out" 2>"$WORK/cmd.err"; then
    :
  else
    echo "FAIL: $description (exit $?)" >&2
    cat "$WORK/cmd.err" >&2
    failures=$((failures + 1))
  fi
}

# Scene: 10x10 shell with a hole [4,6]x[2,8], cut vertically at x=5.
cat >"$WORK/scene.json" <<'JSON'
{
  "operation": "difference",
  "subject": {"fill_rule": "even_odd", "rings": [[[0, 0], [10, 0], [10, 10], [0, 10]]]},
  "clip": {"fill_rule": "even_odd", "rings": [[[4, 2], [6, 2], [6, 8], [4, 8]]]}
}
JSON

assert "split command produces a stitch job" \
  "$CUTPOLY" split "$WORK/scene.json" x 5 "$WORK/job.json"

"$CUTPOLY" stitch "$WORK/job.json" >"$WORK/report.json" 2>"$WORK/stitch.err"
stitch_code=$?
if [ "$stitch_code" -ne 0 ]; then
  echo "FAIL: stitch on split job exited $stitch_code" >&2
  cat "$WORK/stitch.err" >&2
  failures=$((failures + 1))
fi

for needle in '"ok": true' '"digest_match":true' '"area_match":true' \
              '"action":"canceled"' '"action":"absent"' '"parent":0'; do
  if ! grep -qF "$needle" "$WORK/report.json"; then
    echo "FAIL: stitch report missing $needle" >&2
    failures=$((failures + 1))
  fi
done

# The committed sample job must also stitch cleanly with equivalence.
"$CUTPOLY" stitch "$SOURCE_DIR/samples/stitch-job.json" \
  >"$WORK/sample-report.json" 2>"$WORK/sample.err"
sample_code=$?
if [ "$sample_code" -ne 0 ]; then
  echo "FAIL: committed samples/stitch-job.json stitch exited $sample_code" >&2
  cat "$WORK/sample.err" >&2
  failures=$((failures + 1))
elif ! grep -qF '"digest_match":true' "$WORK/sample-report.json"; then
  echo "FAIL: sample stitch report did not match one-shot digest" >&2
  failures=$((failures + 1))
fi

# Inconsistent jobs must be rejected with a non-zero exit.
cat >"$WORK/bad.json" <<'JSON'
{
  "pieces": [
    {"id": "left", "domain": {"min": [0, 0], "max": [5, 10]},
     "request": {"operation": "union", "subject": {"fill_rule": "even_odd",
       "rings": [[[0, 0], [5, 0], [5, 10], [0, 10]]]},
       "clip": {"fill_rule": "even_odd", "rings": []}}, "result": null},
    {"id": "right", "domain": {"min": [5, 0], "max": [10, 10]},
     "request": {"operation": "intersection", "subject": {"fill_rule": "even_odd",
       "rings": [[[5, 0], [10, 0], [10, 10], [5, 10]]]},
       "clip": {"fill_rule": "even_odd", "rings": []}}, "result": null}
  ],
  "seams": [{"id": "s1", "pieces": ["left", "right"], "a": [5, 0], "b": [5, 10]}]
}
JSON
if "$CUTPOLY" stitch "$WORK/bad.json" >"$WORK/bad.out" 2>"$WORK/bad.err"; then
  echo "FAIL: inconsistent operation job was accepted" >&2
  failures=$((failures + 1))
elif ! grep -q "operation" "$WORK/bad.err"; then
  echo "FAIL: rejection message did not explain the inconsistency" >&2
  cat "$WORK/bad.err" >&2
  failures=$((failures + 1))
fi

if [ "$failures" -ne 0 ]; then
  echo "stitch CLI smoke: $failures failure(s)" >&2
  exit 1
fi
echo "stitch CLI smoke assertions passed"

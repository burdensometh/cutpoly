#!/usr/bin/env bash
# End-to-end check for persisted T-contact witnesses and reopen queries.
# Usage: witness_cli_check.sh <cutpoly-binary> <source-dir>
set -euo pipefail

BIN="$1"
SRC="$2"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

REQUEST="$SRC/samples/t-junction.json"
RESULT="$WORK/t-junction.result.json"

# The overlay result carries the witness evidence and is the document the
# cartographer reopens.
"$BIN" overlay "$REQUEST" > "$RESULT"

grep -q '"t_witnesses"' "$RESULT"
grep -q '"hit_edge"' "$RESULT"
grep -q '"terminating_edge"' "$RESULT"
grep -q '"contact_t":\["2/5"\]' "$RESULT"

# Query the persisted result at the exact T point after reopening.
"$BIN" witness "$RESULT" --point 4 0 > "$WORK/w4.json"
grep -q '"found":true' "$WORK/w4.json"
grep -q '"on_result_edge":true' "$WORK/w4.json"
grep -q '"layer_name":"subject"' "$WORK/w4.json"
grep -q '"layer_name":"clip"' "$WORK/w4.json"

# The result-aware inspect path must answer the same witness from the saved file.
"$BIN" inspect "$RESULT" --point 8 0 > "$WORK/i8.json"
grep -q '"found":true' "$WORK/i8.json"
grep -q '"point":\["8","0"\]' "$WORK/i8.json"

# A plain endpoint-to-endpoint touch reports no T witness.
cat > "$WORK/etouch.json" <<'JSON'
{
  "operation": "union",
  "subject": {"fill_rule": "even_odd", "rings": [[[0,0],[2,0],[2,2],[0,2]]]},
  "clip": {"fill_rule": "even_odd", "rings": [[[2,2],[4,2],[4,4],[2,4]]]}
}
JSON
"$BIN" witness "$WORK/etouch.json" | grep -q '"count":0'

# Exact decimal coordinates resolve to the same integer witness.
"$BIN" witness "$RESULT" --point 4.0 0.0 | grep -q '"found":true'

echo "witness CLI checks passed"

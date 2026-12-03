#!/usr/bin/env python3
"""Exercise cutpoly reopen: valid snapshots reopen byte-identically; every
truncated / malformed / inconsistent snapshot must be rejected with exit 1."""
import copy
import json
import os
import subprocess
import sys
import tempfile

ROOT = "/workspace/CP-R17"
BIN = os.path.join(ROOT, "build", "cutpoly")

failures = []


def run_overlay(request_path):
    out = subprocess.run([BIN, "overlay", request_path], check=True,
                         capture_output=True, text=True)
    return json.loads(out.stdout)


def reopen(snapshot, expect_ok, label):
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as handle:
        json.dump(snapshot, handle)
        path = handle.name
    try:
        proc = subprocess.run([BIN, "reopen", path], capture_output=True, text=True)
    finally:
        os.unlink(path)
    if expect_ok:
        if proc.returncode != 0:
            failures.append(f"{label}: expected success, got {proc.returncode}: {proc.stderr.strip()}")
        else:
            reopened = json.loads(proc.stdout)
            # Decimals are display-only and never participate in recovery;
            # the canonical digest is the invariant that must survive.
            if reopened["digest"] != snapshot["digest"]:
                failures.append(f"{label}: reopened digest differs")
            for ring in reopened["rings"]:
                for point in ring["points"]:
                    if "decimal" not in point:
                        failures.append(f"{label}: reopened point lost its decimal pair")
    else:
        if proc.returncode == 0:
            failures.append(f"{label}: expected rejection but reopen succeeded")
        else:
            print(f"reject ok: {label} -> {proc.stderr.strip()}")


def mutate(base, label, fn, expect_ok=False):
    snap = copy.deepcopy(base)
    fn(snap)
    reopen(snap, expect_ok, label)


def main():
    with tempfile.TemporaryDirectory() as workdir:
        hole_req = os.path.join(workdir, "hole.json")
        with open(hole_req, "w") as handle:
            json.dump({
                "operation": "difference",
                "subject": {"fill_rule": "non_zero",
                            "rings": [[[0, 0], [12, 0], [12, 12], [0, 12]]]},
                "clip": {"fill_rule": "even_odd",
                         "rings": [[[3, 3], [9, 3], [9, 9], [3, 9]]]},
            }, handle)
        hole = run_overlay(hole_req)
        reopen(hole, True, "valid hole snapshot")

        rat_req = os.path.join(workdir, "rat.json")
        with open(rat_req, "w") as handle:
            json.dump({
                "operation": "intersection",
                "subject": {"fill_rule": "even_odd",
                            "rings": [[[0, 0], [5, 0], [0, 5]]]},
                "clip": {"fill_rule": "even_odd",
                         "rings": [[[1, -1], [4, 5], [6, -1]]]},
            }, handle)
        rat = run_overlay(rat_req)
        reopen(rat, True, "valid rational snapshot")

        # --- truncation / framing ------------------------------------------------
        mutate(hole, "truncated rings array", lambda s: s["rings"].pop())
        mutate(hole, "output_rings disagrees",
               lambda s: s["statistics"].__setitem__("output_rings", 9))
        mutate(hole, "missing digest", lambda s: s.pop("digest"))
        mutate(hole, "wrong version", lambda s: s.__setitem__("version", 1))
        mutate(hole, "short receipt chain", lambda s: s["receipts"].pop())
        mutate(hole, "reordered receipts",
               lambda s: s["receipts"].__setitem__(0, "normalized"))

        # --- bad exact fractions -------------------------------------------------
        mutate(hole, "decimal-only coordinate (no exact)",
               lambda s: s["rings"][0]["points"][0].pop("exact"))
        mutate(hole, "fraction written as decimal",
               lambda s: s["rings"][0]["points"][0]["exact"].__setitem__(0, "1.5"))
        mutate(hole, "scientific notation fraction",
               lambda s: s["rings"][0]["points"][0]["exact"].__setitem__(0, "1e1"))
        mutate(hole, "plus sign fraction",
               lambda s: s["rings"][0]["points"][0]["exact"].__setitem__(0, "+0"))
        mutate(hole, "zero denominator",
               lambda s: s["rings"][1].__setitem__(
                   "signed_double_area", "-72/0"))
        mutate(hole, "unreduced fraction",
               lambda s: s["rings"][1].__setitem__("signed_double_area", "-144/2"))
        mutate(hole, "non-canonical leading zero",
               lambda s: s["rings"][0]["points"][0]["exact"].__setitem__(0, "00"))
        mutate(hole, "garbage fraction",
               lambda s: s["rings"][0]["points"][0]["exact"].__setitem__(0, "abc"))
        mutate(hole, "truncated numerator",
               lambda s: s["rings"][0]["points"][0]["exact"].__setitem__(0, "1/"))

        # --- decimals never participate: tampered decimal still accepts ---------
        def break_decimal(s):
            s["rings"][0]["points"][0]["decimal"] = [999.25, -888.5]
        mutate(hole, "decimal lies but exact is intact", break_decimal,
               expect_ok=True)
        def drop_decimal(s):
            s["rings"][0]["points"][0].pop("decimal")
        mutate(hole, "decimal field removed", drop_decimal)

        # --- ring orientation / geometry ---------------------------------------
        mutate(hole, "area field disagrees with points",
               lambda s: s["rings"][0].__setitem__("signed_double_area", "289"))
        mutate(hole, "hole flag disagrees with orientation",
               lambda s: s["rings"][1].__setitem__("hole", False))
        mutate(hole, "shell carries a parent",
               lambda s: s["rings"][0].__setitem__("parent", 1))
        mutate(hole, "hole without parent",
               lambda s: s["rings"][1].__setitem__("parent", None))
        mutate(hole, "parent points at a hole",
               lambda s: s["rings"][1].__setitem__("parent", 1))
        mutate(hole, "parent out of range",
               lambda s: s["rings"][1].__setitem__("parent", 7))
        mutate(hole, "hole moved outside its parent",
               lambda s: s["rings"][1]["points"][0]["exact"].__setitem__(
                   1, "99"))
        mutate(hole, "ring missing a vertex",
               lambda s: s["rings"][0]["points"].pop())
        mutate(hole, "ring rotated away from canonical start",
               lambda s: s["rings"][0]["points"].append(s["rings"][0]["points"].pop(0)))
        mutate(hole, "duplicate point inside ring",
               lambda s: s["rings"][0]["points"].insert(1, s["rings"][0]["points"][0]))

        # --- operation / fill metadata ------------------------------------------
        mutate(hole, "unknown operation",
               lambda s: s.__setitem__("operation", "frobnicate"))
        mutate(hole, "unknown fill rule",
               lambda s: s.__setitem__("subject_fill", "winding"))

        # --- digest tampering ----------------------------------------------------
        mutate(hole, "forged digest",
               lambda s: s.__setitem__("digest", "fnv1a64:0000000000000000"))

        # --- contacts ------------------------------------------------------------
        touch_req = os.path.join(workdir, "touch.json")
        with open(touch_req, "w") as handle:
            json.dump({
                "operation": "union",
                "subject": {"fill_rule": "even_odd",
                            "rings": [[[0, 0], [4, 0], [4, 4], [0, 4]]]},
                "clip": {"fill_rule": "even_odd",
                         "rings": [[[4, 0], [8, 0], [8, 4], [4, 4]]]},
            }, handle)
        touch = run_overlay(touch_req)
        reopen(touch, True, "valid contact snapshot")
        mutate(touch, "bad contact kind",
               lambda s: s["contacts"][0].__setitem__("kind", "nonsense"))
        mutate(touch, "bad contact fraction",
               lambda s: s["contacts"][0]["point"].__setitem__(0, "4/0"))
        mutate(touch, "bad overlap_end fraction",
               lambda s: s["contacts"][2]["overlap_end"].__setitem__(1, "x"))

    if failures:
        print("\nFAILURES:")
        for failure in failures:
            print(" -", failure)
        return 1
    print("\nall reopen recovery checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""B02-S1 A12 (越打越上头) x A09 (手快有手慢无) cap model (T01-05 / R11). L2, deterministic expectation model.

Rules (L1, LDCombatCards.cpp): attack speed AS = 0.85 x (1 + 0.02k + bonuses), swing rate clamped to [0.3, 5];
A12 +4% per non-A09 basic hit on the same target (A06 copies count); A09 reads the *uncapped* AS:
extra strikes per swing = floor((AS_u - 1.35) / 0.1) x 18% (expected value used here). A02: every basic hit incl. copies
cuts a random cooling skill 0.5 s. Build: L10 (k=9), 18 agility (+36%), one target, no other AS sources.

Run: python -B docs/research/gameplay/reconstruction/batch-02/A10-A11/a12_a09_caps.py
"""
from __future__ import annotations

import json
import math
import pathlib

HERE = pathlib.Path(__file__).resolve().parent
BASE = 0.85
# DESIGN builds: L10 18 agility; L16 30 agility + S17 (+35%) + N5 2B (+55%) + Y15 at half HP (+50%).
BUILDS = {"L10_agi18": (9, 0.36), "L16_max": (15, 0.6 + 0.35 + 0.55 + 0.5)}
A12_STEP, A09_TH, A09_STEP, A09_RATIO, AS_MAX = 0.04, 1.35, 0.1, 0.18, 5.0

VARIANTS = {
    "now": {},
    "a12_cap10": {"a12_cap": 10},
    "a12_cap10+a09_capped_as": {"a12_cap": 10, "a09_reads_capped": True},
    "a09_max1": {"a09_max": 1.0},
    "a12_cap10+a09_max1": {"a12_cap": 10, "a09_max": 1.0},
    "a09_capped_as": {"a09_reads_capped": True},
    # S6 review: at most one A12 stack per swing (A06 copies on the focus no longer add a stack).
    "a12_cap10_per_swing": {"a12_cap": 10, "per_swing": True},
}


def run(v: dict, a06: bool, build: tuple, horizon: float = 20.0) -> dict:
    level_k, bonus = build
    t, stacks, swing, hits, primaries = 0.0, 0, 0, 0.0, 0
    marks = {}
    while t < horizon:
        ratio = 1 + 0.02 * level_k + bonus + A12_STEP * stacks
        as_u = BASE * ratio
        as_eff = min(as_u, AS_MAX)
        read = as_eff if v.get("a09_reads_capped") else as_u
        extra = max(0.0, math.floor((read - A09_TH) / A09_STEP + 1e-9) * A09_RATIO)
        extra = min(extra, v.get("a09_max", extra))
        swing += 1
        third = swing % 3 == 0
        copies = 1 if (a06 and third) else 0
        hits += 1 + copies + extra * (1 + copies)  # A09 copies the primary only; A06 copy approximated alike
        primaries += 1
        stacks = min(stacks + 1 + (0 if v.get("per_swing") else copies), v.get("a12_cap", 10**9))
        t += 1 / as_eff
        if "full_at" not in marks and stacks >= v.get("a12_cap", 10**9):
            marks["full_at"] = round(t, 2)
        for mark in (3, 6, 10, 20):
            if t >= mark and mark not in marks:
                marks[mark] = {"stacks": stacks, "as_uncapped": round(as_u, 2), "swing_rate": round(as_eff, 2),
                               "hits_per_swing": round(1 + extra, 2), "cum_hits": round(hits, 1)}
    return marks


def main() -> int:
    out = {}
    for bname, build in BUILDS.items():
        base_rate = min(BASE * (1 + 0.02 * build[0] + build[1]), AS_MAX)
        out[bname] = {"no_cards_swing_rate": round(base_rate, 3), "variants": {}}
        for name, v in VARIANTS.items():
            for a06 in (False, True):
                res = run(v, a06, build)
                for mark, row in res.items():
                    if not isinstance(row, dict):
                        continue
                    row["vs_no_cards"] = round(row["cum_hits"] / (base_rate * mark), 2)
                    # A02 (R11): seconds of cooldown cut per second if copies count (0.5 s each)
                    row["a02_cut_per_s_if_copies_count"] = round(row["cum_hits"] / mark * 0.5, 1)
                out[bname]["variants"][f"{name}{'+A06' if a06 else ''}"] = res
    (HERE / "a12_a09_caps.json").write_text(json.dumps(out, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    for bname, block in out.items():
        for name, res in block["variants"].items():
            print(bname, name, {m: (r["stacks"], r["swing_rate"], r["hits_per_swing"], r["vs_no_cards"],
                                    r["a02_cut_per_s_if_copies_count"]) if isinstance(r, dict) else r
                                for m, r in res.items()})
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

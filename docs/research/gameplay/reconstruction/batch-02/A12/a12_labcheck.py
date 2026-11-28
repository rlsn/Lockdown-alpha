"""A12 cross-check against the aligned GameplayResearchLab (S0, schedule "mid"): same archetypes and judging criteria on both.

Runs (1) the Lab's simulate_draft_and_formation and (2) a12_draft_sim's player on the Lab's 12 ARCHETYPE_DEFS with the
Lab's criteria (viable = a preferred active + >=2 core/catalyst cards; transformative = >= transformative_min_core with a
catalyst or 3 cores) and the Lab's "mid" schedule (L12, 8 card offers). Differences left on purpose are listed in A12.md §4.

Usage: python a12_labcheck.py [trials] -> a12_labcheck.json
"""
from __future__ import annotations

import json
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
sys.path[:0] = [str(HERE), str(ROOT / "Scripts")]
import a12_draft_sim as B  # noqa: E402
import GameplayResearchLab as L  # noqa: E402

LAB_MID = [("L", 1), ("A", 1), ("C", "base"), ("L", 2), ("A", 2), ("L", 3), ("C", "base"), ("L", 5), ("A", 3), ("C", "base"),
           ("R", 1), ("L", 6), ("C", "base"), ("C", "base"), ("L", 9), ("A", 4), ("C", "base"), ("R", 2), ("C", "base"),
           ("L", 12), ("C", "base"), ("R", 3)]


def judge(p, arch):
    cards = arch["core_cards"] | arch["catalyst_cards"]
    held = {B.CID[i] for i in p.installed()}
    core, cat = len(held & arch["core_cards"]), len(held & arch["catalyst_cards"])
    act = any(a in arch["preferred_actives"] for a in p.actives)
    viable = act and core + cat >= arch["viable_min_core"]
    trans = viable and core + cat >= arch["transformative_min_core"] and (cat >= 1 or core >= 3)
    return viable, trans, act, len(held & cards)


class OneReroll:
    def __init__(self, p):
        self.p, self.orig = p, p.on_card

    def __call__(self, source):
        p = self.p
        bank = p.rerolls
        p.rerolls = min(1, bank)
        used = p.rerolls_used
        self.orig(source)
        p.rerolls = bank - (p.rerolls_used - used)


def own_model(trials, sched, mode):
    rng = random.Random(5)
    v = t = a = 0
    n = 0
    for arch in L.ARCHETYPE_DEFS:
        B.PRESETS["_lab"] = (sorted(arch["preferred_actives"]), {c: 1 for c in arch["core_cards"] | arch["catalyst_cards"]})
        for _ in range(trials):
            p = B.Player(random.Random(rng.random()), "target", "_lab", shop_budget=0)
            if mode == "one_reroll":  # the Lab's player: at most one reroll per offer, 6 per match
                p.on_card = OneReroll(p)
            p.run(sched)
            vi, tr, ac, _ = judge(p, arch)
            v += vi
            t += tr
            a += ac
            n += 1
        del B.PRESETS["_lab"]
    return {"viable": round(v / n, 3), "transformative": round(t / n, 3), "has_preferred_active": round(a / n, 3)}


def main():
    trials = int(sys.argv[1]) if len(sys.argv) > 1 else 300
    lab = L.simulate_draft_and_formation(L.CatalogModel.load(), trials_per_regime=trials * 12, schedule="mid")["regimes"]
    out = {
        "lab_S0_mid": {k: lab["S0_CurrentBaseline"][k] for k in ("viable_formation_rate", "transformative_formation_rate",
                                                                 "forced_pivot_rate", "card_offers_per_trial")},
        "a12_lab_mid_all_rerolls": own_model(trials, LAB_MID, "all"),
        "a12_lab_mid_one_reroll": own_model(trials, LAB_MID, "one_reroll"),
        "a12_native_L8_all_rerolls": own_model(trials, B.SCHEDULES["native_L8"], "all"),
    }
    (HERE / "a12_labcheck.json").write_text(json.dumps(out, indent=1), encoding="utf-8")
    print(json.dumps(out, indent=1))


if __name__ == "__main__":
    main()

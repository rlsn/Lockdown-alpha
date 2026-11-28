"""A12 medal supply model (L1/L2): medals per contender per match and the chance of a tier II / tier III fusion.

Sources (main b92f4b6c): MEDAL.LevelChance on levels without a card offer (LDDevelopmentDirector.cpp:1564), per-monster camp
last hit by tier (LDGrowthDirector.cpp:450, CampMedalChanceBp), MEDAL.EventChance on airdrop/locker/flag/arena/peddler
(LDGameModeAirdrop.cpp:97, LDGameModePacing.cpp:224, LDCampDirector.cpp:1588), REWARD.KillMedalChance on every contender
kill (LDGrowthDirector.cpp:432), the Boss's BossMedal offer = pick 1 of 5 (LDProgressionRules.cpp:2271; MEDAL.BossChance is
never read), shop 1 random medal for 4 points. Colours are uniform except the Boss pick.
Per-profile exposure counts (camp last hits, events, kills) are ASSUMPTIONS until native counts arrive (request via S6).
"""
from __future__ import annotations

import json
import math
import random
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
P = json.loads((HERE.parents[5] / "Content" / "Lockdown" / "Data" / "Demo" / "demo_content.json").read_text(encoding="utf-8"))["parameters"]


def bp(k):
    return P[k]["bp"] / 10000


LEVEL, EVENT, KILL = bp("MEDAL.LevelChance"), bp("MEDAL.EventChance"), bp("REWARD.KillMedalChance")
CAMP = {"Low": bp("MEDAL.CampLowChance"), "High": bp("MEDAL.CampHighChance"), "Elite": bp("MEDAL.CampEliteChance"),
        "Ancient": bp("MEDAL.CampAncientChance")}
EVERY = P["CARDS.OfferEveryLevels"]
# Lobby supply per match: camps reset each of 3 segments; monsters per full clear Low 54 / High 20 / Elite 4 / Ancient 2.
LOBBY_CAMP = {"Low": 162, "High": 60, "Elite": 12, "Ancient": 6}
LOBBY_EVENTS = 6 + 4 + 2 + 1 + 1  # airdrops, lockers, flags, arena, peddler

# Calibrated on B02-S6 native logs (63 AI x match, REVIEW/draft_stats.json): medals 1.24 committed (contender kill 0.87,
# airdrop 0.25, camp 0.06, flag 0.03, peddler 0.02) + 0.35 level-up (LD_MEDAL_PREPARE); camp last hits per contender
# Low 27.8, High 3.6, Elite 0.11; Boss kill 0.13; final level median 8. "native" reproduces that mean; "leader" (L15, the
# contender who also takes the Boss) is an assumption.
PROFILES = {
    "native_L8": dict(level=8, kills=3.5, events=1.3, camp={"High": 3.6, "Elite": 0.11, "Ancient": 0.0}),
    "leader_L15": dict(level=15, kills=8.0, events=4.0, camp={"High": 10.0, "Elite": 1.0, "Ancient": 0.5}),
}


def poisson(rng, lam):
    k, p, l = 0, rng.random(), math.exp(-lam)
    while p > l:
        k += 1
        p *= rng.random()
    return k


def one_match(rng, prof, shop, boss, planned):
    colours = Counter()
    rolls = [LEVEL] * len([l for l in range(2, prof["level"] + 1) if l % EVERY])
    rolls += [KILL] * poisson(rng, prof["kills"]) + [EVENT] * poisson(rng, prof["events"])
    for tier, n in prof["camp"].items():
        rolls += [CAMP[tier]] * poisson(rng, n)
    for p in rolls:
        if rng.random() < p:
            colours[rng.randrange(5)] += 1
    if shop == "random":
        colours[rng.randrange(5)] += 1
    def lead(options=range(5)):
        if planned and 0 in options:
            return 0
        return max(options, key=lambda c: (colours[c], -c))
    if boss == "directed":
        colours[lead()] += 1
    elif boss == "pick3":
        colours[lead(rng.sample(range(5), 3))] += 1
    elif boss == "random":
        colours[rng.randrange(5)] += 1
    if shop == "directed":
        colours[lead()] += 1
    return colours


def simulate(prof, shop, boss, n=200000, seed=7):
    rng = random.Random(seed)
    count, t2, t3, want3 = Counter(), 0, 0, 0
    for _ in range(n):
        c = one_match(rng, prof, shop, boss, False)
        count[min(sum(c.values()), 12)] += 1
        best = max(c.values(), default=0)
        t2 += best >= 2
        t3 += best >= 3
        want3 += one_match(rng, prof, shop, boss, True)[0] >= 3  # a colour fixed before the match (the build's element)
    return {"mean": round(sum(k * v for k, v in count.items()) / n, 2),
            "count_dist": {k: round(v / n, 3) for k, v in sorted(count.items())},
            "p_tier2_any": round(t2 / n, 3), "p_tier3_any": round(t3 / n, 3), "p_tier3_planned_colour": round(want3 / n, 3)}


def main():
    out = {"lobby_expected_per_match": {
        "camp": round(sum(LOBBY_CAMP[t] * CAMP[t] for t in CAMP), 2), "events": round(LOBBY_EVENTS * EVENT, 2)}}
    for name, prof in PROFILES.items():
        out[name] = {}
        for shop in ("none", "random", "directed"):
            for boss in ("none", "directed", "pick3", "random"):
                out[name][f"shop_{shop}|boss_{boss}"] = simulate(prof, shop, boss)
    (HERE / "a12_medals.json").write_text(json.dumps(out, indent=1), encoding="utf-8")
    for name in PROFILES:
        for k, v in out[name].items():
            print(name, k, v["mean"], v["p_tier2_any"], v["p_tier3_any"], v["p_tier3_planned_colour"])


if __name__ == "__main__":
    main()

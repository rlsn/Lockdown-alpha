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

PROFILES = {  # final level, share of camp last hits in an 8-player lobby, events won, contender kills, boss
    "low_L9": dict(level=9, camp_share=1 / 12, events=1, kills=1, boss=False),
    "mid_L12": dict(level=12, camp_share=1 / 8, events=2, kills=2, boss=False),
    "high_L15": dict(level=15, camp_share=1 / 4, events=5, kills=5, boss=True),
}


def trials_of(profile):
    lv = [l for l in range(2, profile["level"] + 1) if l % EVERY]
    rolls = [LEVEL] * len(lv) + [EVENT] * profile["events"] + [KILL] * profile["kills"]
    for tier, n in LOBBY_CAMP.items():
        rolls += [CAMP[tier]] * round(n * profile["camp_share"])
    return rolls


def simulate(profile, shop, n=200000, seed=7):
    rng = random.Random(seed)
    rolls = trials_of(profile)
    count, t2, t3 = Counter(), 0, 0
    for _ in range(n):
        colours = Counter()
        for p in rolls:
            if rng.random() < p:
                colours[rng.randrange(5)] += 1
        if shop:
            colours[rng.randrange(5)] += 1
        if profile["boss"]:  # the Boss pick completes the leading colour
            lead = max(range(5), key=lambda c: colours[c])
            colours[lead] += 1
        total = sum(colours.values())
        count[min(total, 8)] += 1
        best = max(colours.values(), default=0)
        t2 += best >= 2
        t3 += best >= 3
    return {"expected_medals": round(sum(rolls) + shop + profile["boss"], 2),
            "count_dist": {k: round(v / n, 3) for k, v in sorted(count.items())},
            "p_tier2_any_colour": round(t2 / n, 3), "p_tier3_any_colour": round(t3 / n, 3)}


def main():
    out = {"lobby_expected_per_match": {
        "camp": round(sum(LOBBY_CAMP[t] * CAMP[t] for t in CAMP), 2),
        "events": round(LOBBY_EVENTS * EVENT, 2), "boss_pick": 1}}
    for name, prof in PROFILES.items():
        out[name] = {"no_shop": simulate(prof, 0), "shop_buy": simulate(prof, 1)}
    (HERE / "a12_medals.json").write_text(json.dumps(out, indent=1), encoding="utf-8")
    print(json.dumps(out, indent=1))


if __name__ == "__main__":
    main()

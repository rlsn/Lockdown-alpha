"""A12 draft baseline: a native-faithful model of card/active offers, rerolls and the rest shop (L1 exact + L2 Monte Carlo).

Mirrors (main b92f4b6c):
  - card offer draw  LDProgressionRules.cpp ProgressionDrawCardsWeighted / CardDrawWeight / HasValidSkillHost / BuildVocab
  - opening active   LDProgressionRules.cpp DrawActiveOffer (three buckets), later actives weighted 2 toward invested scaling
  - shop shelf       LDProgressionRules.cpp DrawShop (2 vocab slots x1.8 on any shared key, 2 plain, no host filter)
  - rerolls          CARDS.FreeRerolls at start + CARDS.RerollsPerRest at R1-R3; first shop refresh free, +1 point after
Simplifications (documented in A12.md): skill branches are not chosen (branch vocab ignored), stat weighting assumes the
player leans to the target's first active, offer counts per match follow the three schedules below (assumed, not measured).

Usage: python a12_draft_sim.py [trials] > writes a12_baseline.json next to this file.
"""
from __future__ import annotations

import bisect
import itertools
import json
import math
import random
import statistics
import subprocess
import sys
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
PAYLOAD = ROOT / "Content" / "Lockdown" / "Data" / "Demo" / "demo_content.json"
G = json.loads(PAYLOAD.read_text(encoding="utf-8"))
P = G["parameters"]
NAME = {d["id"]: d.get("name_text", d["id"]) for d in G["display"]}

VOCAB_KEYS = sorted({v for c in G["cards"] for v in c["vocab"]} | {v for a in G["abilities"] for v in a["vocab"]})
BIT = {v: 1 << i for i, v in enumerate(VOCAB_KEYS)}


def mask(keys):
    m = 0
    for k in keys:
        m |= BIT[k]
    return m


def bp(x):
    return x["bp"] / 10000 if isinstance(x, dict) else float(x)


VOCAB_W = bp(P["CARDS.VocabWeight"])            # 1.2; two or more shared keys: x1.5 of it = 1.8
SHOP_VOCAB_W = bp(P["SHOP.VocabWeight"])        # 1.8 on any shared key, first SHOP.VocabCardSlots slots
OFFER_SIZE = P["CARDS.OfferSize"]
FREE_REROLLS, REROLLS_PER_REST = P["CARDS.FreeRerolls"], P["CARDS.RerollsPerRest"]
SHOP_SLOTS, SHOP_VOCAB_SLOTS = P["SHOP.CardSlots"], P["SHOP.VocabCardSlots"]
CAP_BASE, CAP_PER = P["CARDS.CapacityBase"], P["CARDS.LevelsPerSlot"]

CARDS = [c for c in G["cards"] if c["form"] != "medal"]
CID = [c["id"] for c in CARDS]
IDX = {c: i for i, c in enumerate(CID)}
WEIGHT = [c.get("drop_weight", 100) for c in CARDS]
VMASK = [mask(c["vocab"]) for c in CARDS]
FORM = [c["form"] for c in CARDS]
HOST_HIT = [set(c.get("host_hit_types") or []) for c in CARDS]
HOST_CTRL = [bool(c.get("host_control")) for c in CARDS]


def rarity(w):  # LDProgression::CardRarityOf
    return 2 if w <= 12 else 1 if w <= 35 else 0


RARITY = [rarity(w) for w in WEIGHT]
ABIL = {a["id"]: a for a in G["abilities"]}
AMASK = {a["id"]: mask(a["vocab"]) for a in G["abilities"]}
A_CTRL = {a["id"]: "control" in a["vocab"] for a in G["abilities"]}  # vocab "control" == HasControl on base effects
A_AD = {a["id"]: any(e.get("ad_ratio", {}).get("bp", 0) > 0 for e in a["effects"]) for a in G["abilities"]}
A_AP = {a["id"]: any(e.get("ap_ratio", {}).get("bp", 0) > 0 for e in a["effects"]) for a in G["abilities"]}
OPENING = [a["id"] for a in G["abilities"] if a["opening"]]
WORKS = {"active_quick_meeting", "active_flyer_trap", "active_desk_fan", "active_school_bag", "active_cordon_tape"}

# Native breakout presets (LDBreakoutPresets.cpp:14-73): actives, cards with multiplicity. AI navigation targets.
PRESETS = {
    "skill_engine": (["active_snark_bolt", "active_zap", "active_calculus_drop"],
                     {"card_next_up": 3, "card_encore": 1, "card_quick_brain": 1}),
    "attack_speed": (["active_triple_combo"], {"card_heated_up": 1, "card_quick_hands": 1, "card_solid_punch": 1, "card_next_up": 1}),
    "lifesteal": (["active_seethe", "active_quick_meeting", "active_charged_ram"],
                  {"card_blood_price": 2, "card_skill_drain": 1, "card_overfed": 1, "card_grow_fat": 1, "card_punch_heal": 1}),
    "big_one": (["active_calculus_drop"], {"card_charge_up": 1, "card_skill_crit": 1, "card_held_shot": 1, "card_big_one": 1}),
    "hedgehog": (["active_not_mad", "active_stare_down", "active_brace"], {"card_thick_hide": 1, "card_spiky_hide": 2, "card_tough_skin": 1}),
    "element_loop": (["active_seethe", "active_hose_down", "active_zap"],
                     {"card_wave_after": 1, "card_reaction_refund": 1, "card_louder_blast": 1, "card_blast_reload": 1}),
    "dash_ghost": (["active_bail_out"], {"card_bump_reset": 1, "card_pass_through": 1, "card_dash_punch": 1}),
    "snowball": (["active_crotch_grab", "active_pants_down"], {"card_takedown": 1, "card_kill_streak": 1}),
    "berserk": (["active_triple_combo", "active_unplug"],
                {"card_berserk": 1, "card_hang_on": 1, "card_blood_price": 1, "card_punch_heal": 1, "card_desperado": 1}),
    "minefield": (["active_quick_meeting", "active_flyer_trap", "active_cordon_tape"],
                  {"card_double_stall": 1, "card_turf_growth": 1, "card_move_turf": 1, "card_ice_trail": 1}),
}

# Offer schedules. Calibrated on B02-S6 native logs (8 BotMatch, 63 AI x match; REVIEW/draft_stats.json): per contender
# 7.48 card offers (level 2.48, contender kills 2.49, opening 1, field 0.63, bounty 0.27, Boss 0.13+0.13, events 0.29),
# final level mean 8.4, median 8, range 5-15. "native_L8" is the median contender; "low_L6" and "leader_L15" bracket the range
# (their event shares are assumptions). AI never rerolls; the players here do (human-like).
# Events: ("A", n) active offer n; ("C", source) card offer; ("R", k) rest k with shop; ("L", level) level reached.
# Sources: base 3 cards; "x5" five cards; "rare" bounty (rare floor); "legend" Boss (legendary floor).
SCHEDULES = {
    "low_L6": [("L", 1), ("A", 1), ("C", "base"), ("L", 2), ("A", 2), ("L", 3), ("C", "base"), ("C", "base"), ("R", 1),
               ("L", 5), ("A", 3), ("L", 6), ("C", "base"), ("R", 2), ("C", "base"), ("R", 3)],
    "native_L8": [("L", 1), ("A", 1), ("C", "base"), ("L", 2), ("A", 2), ("L", 3), ("C", "base"), ("C", "base"), ("R", 1),
                  ("L", 5), ("A", 3), ("L", 6), ("C", "base"), ("C", "base"), ("C", "base"), ("R", 2), ("L", 8),
                  ("C", "base"), ("R", 3)],
    "leader_L15": [("L", 1), ("A", 1), ("C", "base"), ("L", 2), ("A", 2), ("L", 3), ("C", "base"), ("C", "base"), ("C", "base"),
                   ("L", 5), ("A", 3), ("R", 1), ("L", 6), ("C", "base"), ("C", "base"), ("C", "x5"), ("L", 9), ("A", 4),
                   ("C", "base"), ("C", "base"), ("R", 2), ("L", 12), ("C", "base"), ("C", "rare"), ("C", "legend"), ("L", 15),
                   ("C", "base"), ("C", "base"), ("R", 3)],
}


# ---------------------------------------------------------------------------------------------------------------- native rules
def host_ok(i, actives):
    if FORM[i] != "skill":
        return True
    for a in actives:
        if HOST_HIT[i] and ABIL[a]["hit_type"] not in HOST_HIT[i]:
            continue
        if HOST_CTRL[i] and not A_CTRL[a]:
            continue
        return True
    return False


def build_vocab(installed, actives):
    v = 0
    for i in installed:
        v |= VMASK[i]
    for a in actives:
        v |= AMASK[a]
    return v


def factor(i, vocab):
    shared = bin(VMASK[i] & vocab).count("1")
    return VOCAB_W * 1.5 if shared >= 2 else VOCAB_W if shared == 1 else 1.0


_pool_cache: dict = {}


def offer_pool(vocab, actives, floor):
    key = (vocab, tuple(sorted(actives)), floor)
    hit = _pool_cache.get(key)
    if hit is None:
        def build(enforce):
            return [(i, WEIGHT[i] * factor(i, vocab)) for i in range(len(CARDS))
                    if RARITY[i] >= floor and (not enforce or host_ok(i, actives))]
        pool = build(True)
        if len(pool) < OFFER_SIZE and floor > 0:
            pool = build(False)
        hit = _pool_cache[key] = pool
    return hit


def draw(rng, pool, k):
    pool = list(pool)
    out = []
    for _ in range(min(k, len(pool))):
        acc = list(itertools.accumulate(w for _, w in pool))
        j = bisect.bisect_right(acc, rng.random() * acc[-1])
        out.append(pool.pop(min(j, len(pool) - 1))[0])
    return out


def draw_offer(rng, vocab, actives, source):
    floor = {"rare": 1, "legend": 2}.get(source, 0)
    size = 5 if source == "x5" else OFFER_SIZE
    return draw(rng, offer_pool(vocab, actives, floor), size)


def draw_shop(rng, vocab):
    pool = [(i, WEIGHT[i]) for i in range(len(CARDS))]
    out = []
    for slot in range(SHOP_SLOTS):
        weighted = [(i, w * (SHOP_VOCAB_W if slot < SHOP_VOCAB_SLOTS and VMASK[i] & vocab else 1.0)) for i, w in pool]
        acc = list(itertools.accumulate(w for _, w in weighted))
        j = min(bisect.bisect_right(acc, rng.random() * acc[-1]), len(pool) - 1)
        out.append(pool.pop(j)[0])
    return out


def _b1(a): return ABIL[a]["hit_type"] in ("targeted", "self") and A_AD[a]
def _b2(a): return ABIL[a]["hit_type"] in ("projectile", "area") or (ABIL[a]["hit_type"] == "targeted" and not A_AD[a])
def _b3(a): return ABIL[a]["hit_type"] == "dash" or A_CTRL[a]


def _opening_sets():
    """Exact distribution of the opening offer: one uniform pick per bucket (melee AD / ranged-area-spell / dash-or-control)."""
    dist: Counter = Counter()

    def rec(remaining, buckets, prob, chosen):
        if not buckets:
            dist[tuple(sorted(chosen))] += prob
            return
        fits = [a for a in remaining if buckets[0](a)]
        if not fits:
            rec(remaining, buckets[1:], prob, chosen)
            return
        for a in fits:
            rec([x for x in remaining if x != a], buckets[1:], prob / len(fits), chosen + [a])

    rec(list(OPENING), [_b1, _b2, _b3], 1.0, [])
    assert all(len(s) == 3 for s in dist), "every opening bucket is non-empty in the current catalog"
    return list(dist.keys()), list(dist.values())


OPEN_DIST = _opening_sets()


def opening_active_exact():
    sets, probs = OPEN_DIST
    n, k = len(OPENING), len(WORKS & set(OPENING))
    return {"per_skill": {a: sum(p for s, p in zip(sets, probs) if a in s) for a in OPENING},
            "p_any_works": sum(p for s, p in zip(sets, probs) if WORKS & set(s)),
            "p_any_works_uniform_hypergeometric": 1 - math.comb(n - k, 3) / math.comb(n, 3),
            "buckets": {name: [a for a in OPENING if f(a)] for name, f in (("b1", _b1), ("b2", _b2), ("b3", _b3))}}


def draw_active(rng, ordinal, held, lean_ad):
    if ordinal == 1:
        sets, probs = OPEN_DIST
        return list(rng.choices(sets, probs)[0])
    elig = [a for a in ABIL if a not in held]
    w = [2 if (A_AD[a] if lean_ad else A_AP[a]) else 1 for a in elig]
    out = []
    for _ in range(min(3, len(elig))):
        j = rng.choices(range(len(elig)), w)[0]
        out.append(elig.pop(j))
        w.pop(j)
    return out


# --------------------------------------------------------------------------------------------------------------------- players
class Player:
    def __init__(self, rng, policy, target=None, pivot_at=None, pivot_to=None, shop_budget=0):
        self.rng, self.policy, self.target = rng, policy, target
        self.pivot_at, self.pivot_to = pivot_at, pivot_to
        self.shop_budget = shop_budget
        self.actives: list[str] = []
        self.owned: Counter = Counter()
        self.level = 1
        self.rerolls = FREE_REROLLS
        self.rerolls_used = 0
        self.offers = 0
        self.formed_at = None
        self.half_at = None
        self.phase = 0
        self.legend_seen = 0
        self.points_spent = 0

    # target helpers
    def need(self):
        if not self.target:
            return Counter()
        _, cards = PRESETS[self.target]
        return Counter({IDX[c]: n - self.owned[IDX[c]] for c, n in cards.items() if self.owned[IDX[c]] < n})

    def tvocab(self):
        _, cards = PRESETS[self.target]
        return build_vocab([IDX[c] for c in cards], PRESETS[self.target][0])

    def capacity(self):
        return CAP_BASE + max(0, (self.level - 1) // CAP_PER)

    def installed(self):
        cap = self.capacity()
        tset = set(IDX[c] for c in PRESETS[self.target][1]) if self.target else set()
        items = sorted(self.owned.elements(), key=lambda i: (i not in tset, -RARITY[i], i))
        return items[:cap]

    def vocab(self):
        return build_vocab(self.installed(), self.actives)

    def status(self):
        if not self.target:
            return False, False
        acts, cards = PRESETS[self.target]
        has_act = not acts or any(a in self.actives for a in acts)
        distinct = sum(1 for c in cards if self.owned[IDX[c]] > 0)
        return has_act and distinct == len(cards), has_act and distinct >= math.ceil(len(cards) / 2)

    def mark(self):
        full, half = self.status()
        if half and self.half_at is None:
            self.half_at = self.phase
        if full and self.formed_at is None:
            self.formed_at = self.phase

    # decisions
    def on_active(self, ordinal):
        lean_ad = A_AD[PRESETS[self.target][0][0]] if self.target and PRESETS[self.target][0] else self.rng.random() < 0.5
        opts = draw_active(self.rng, ordinal, set(self.actives), lean_ad)
        if not opts:
            return
        if self.policy == "random" or not self.target:
            pick = self.rng.choice(opts)
        else:
            acts = PRESETS[self.target][0]
            tv = self.tvocab()
            pick = max(opts, key=lambda a: (a in acts, bin(AMASK[a] & tv).count("1"), self.rng.random()))
        if len(self.actives) < 3:
            self.actives.append(pick)
        elif self.target and self.policy != "random" and pick in PRESETS[self.target][0]:
            drop = next((a for a in self.actives if a not in PRESETS[self.target][0]), None)
            if drop:
                self.actives[self.actives.index(drop)] = pick

    def on_card(self, source):
        opts = draw_offer(self.rng, self.vocab(), self.actives, source)
        self.offers += 1
        self.legend_seen += any(RARITY[i] == 2 for i in opts)
        if self.policy == "random":
            self.owned[self.rng.choice(opts)] += 1
            return
        if self.policy == "drift":
            v = self.vocab()
            pick = max(opts, key=lambda i: (bin(VMASK[i] & v).count("1"), RARITY[i], self.rng.random()))
            self.owned[pick] += 1
            return
        need = self.need()
        hits = [i for i in opts if need[i] > 0]
        while not hits and self.rerolls > 0 and need:
            self.rerolls -= 1
            self.rerolls_used += 1
            opts = draw_offer(self.rng, self.vocab(), self.actives, source)
            self.legend_seen += any(RARITY[i] == 2 for i in opts)
            hits = [i for i in opts if need[i] > 0]
        if hits:
            pick = max(hits, key=lambda i: (RARITY[i], need[i]))
        else:
            tv = self.tvocab()
            pick = max(opts, key=lambda i: (bin(VMASK[i] & tv).count("1"), self.rng.random()))
        self.owned[pick] += 1

    def on_rest(self, k):
        self.rerolls += REROLLS_PER_REST
        if self.policy != "target" or self.shop_budget <= 0:
            return
        budget = self.shop_budget
        for refresh in range(2):  # the shelf and the free first refresh
            shelf = draw_shop(self.rng, self.vocab())
            for i in shelf:
                price = 2 + RARITY[i]
                if self.need()[i] > 0 and price <= budget:
                    self.owned[i] += 1
                    budget -= price
                    self.points_spent += price
            if not self.need():
                break

    def run(self, schedule):
        for kind, arg in schedule:
            if kind == "L":
                self.level = arg
            elif kind == "A":
                self.on_active(arg)
            elif kind == "C":
                self.on_card(arg)
            elif kind == "R":
                self.on_rest(arg)
                self.mark()
                self.phase = arg
                if self.pivot_at == arg:
                    self.target = self.pivot_to
                    self.formed_at = self.half_at = None
            self.mark()
        self.phase = 4
        self.mark()
        return self


# --------------------------------------------------------------------------------------------------------------------- metrics
def pool_stats():
    total = sum(WEIGHT)
    by = Counter()
    for w in WEIGHT:
        by[rarity(w)] += w
    return {"cards": len(CARDS), "total_weight": total,
            "count_by_rarity": dict(Counter(RARITY)), "weight_share_by_rarity": {r: round(by[r] / total, 4) for r in by},
            "p_specific_in_offer_no_vocab": {r: round(1 - math.prod(1 - w / (total - j * 100) for j in range(3)), 5)
                                             for r, w in ((0, 100), (1, 22), (2, 6))}}


def vocab_dilution(players):
    shares = []
    for p in players:
        v = p.vocab()
        pool = offer_pool(v, p.actives, 0)
        boosted = sum(1 for i, _ in pool if VMASK[i] & v)
        shares.append(boosted / len(pool))
    return round(statistics.fmean(shares), 3)


DRIFT: dict = {}
# one common / rare / legendary each, with and without a skill host requirement
HUNT_CARDS = ["card_quick_hands", "card_spiky_hide", "card_blood_price", "card_skill_crit", "card_held_shot", "card_wave_after"]


def run(trials):
    rng = random.Random(20261129)
    out: dict = {"commit": subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True,
                                          text=True).stdout.strip(),
                 "trials": trials, "pool": pool_stats()}
    od = opening_active_exact()
    out["opening_active"] = {"p_any_works": round(od["p_any_works"], 4),
                             "p_any_works_uniform_hypergeometric": round(od["p_any_works_uniform_hypergeometric"], 4),
                             "per_skill": {a: round(p, 4) for a, p in sorted(od["per_skill"].items(), key=lambda kv: -kv[1])},
                             "buckets": od["buckets"]}
    # preset rarity profile
    out["presets"] = {k: {"actives": a, "cards": {c: [n, ["C", "R", "L"][RARITY[IDX[c]]], FORM[IDX[c]]] for c, n in cs.items()}}
                      for k, (a, cs) in PRESETS.items()}
    res: dict = {}
    for sched_name, sched in SCHEDULES.items():
        n_offers = sum(1 for k, _ in sched if k == "C")
        res[sched_name] = {"card_offers": n_offers}
        for policy, budget in (("target", 0), ("target", 6), ("random", 0)):
            label = f"{policy}_shop{budget}" if policy == "target" else policy
            per = {}
            for t in PRESETS:
                ps = [Player(random.Random(rng.random()), policy, t, shop_budget=budget).run(sched) for _ in range(trials)]
                formed = [p.formed_at for p in ps]
                half = [p.half_at for p in ps]
                per[t] = {
                    "formed_by_F1": round(sum(1 for f in formed if f is not None and f < 1) / trials, 3),
                    "formed_by_F2": round(sum(1 for f in formed if f is not None and f < 2) / trials, 3),
                    "formed_final": round(sum(1 for f in formed if f is not None) / trials, 3),
                    "half_by_F1": round(sum(1 for f in half if f is not None and f < 1) / trials, 3),
                    "half_by_F2": round(sum(1 for f in half if f is not None and f < 2) / trials, 3),
                    "half_final": round(sum(1 for f in half if f is not None) / trials, 3),
                    "has_preset_active": round(sum(1 for p in ps if any(a in p.actives for a in PRESETS[t][0])) / trials, 3),
                    "mean_distinct": round(statistics.fmean(sum(1 for c in PRESETS[t][1] if p.owned[IDX[c]]) for p in ps), 2),
                    "rerolls_used": round(statistics.fmean(p.rerolls_used for p in ps), 2),
                    "points_spent": round(statistics.fmean(p.points_spent for p in ps), 2),
                }
            res[sched_name][label] = per
        # pivot: commit to A, switch to B at rest k (B != A, uniform), vs committed-from-start (target_shop0)
        piv = {}
        for k in (1, 2):
            ok = 0
            names = list(PRESETS)
            for n in range(trials * 2):
                a = names[n % len(names)]
                b = rng.choice([x for x in names if x != a])
                p = Player(random.Random(rng.random()), "target", a, pivot_at=k, pivot_to=b).run(sched)
                ok += p.half_at is not None
            piv[f"pivot_at_R{k}_half_final"] = round(ok / (trials * 2), 3)
        piv["committed_half_final_mean"] = round(statistics.fmean(v["half_final"] for v in res[sched_name]["target_shop0"].values()), 3)
        piv["random_half_final_mean"] = round(statistics.fmean(v["half_final"] for v in res[sched_name]["random"].values()), 3)
        res[sched_name]["pivot"] = piv
        # single-card hunt: a player who only wants card X (rerolls spent on it), no shop / shop 6
        hunt = {}
        for cid in HUNT_CARDS:
            PRESETS["_hunt"] = ([], {cid: 1})
            for budget in (0, 6):
                ps = [Player(random.Random(rng.random()), "target", "_hunt", shop_budget=budget).run(sched) for _ in range(trials)]
                hunt[f"{cid}|shop{budget}"] = {
                    "by_F1": round(sum(1 for q in ps if q.half_at is not None and q.half_at < 1) / trials, 3),
                    "by_F2": round(sum(1 for q in ps if q.half_at is not None and q.half_at < 2) / trials, 3),
                    "final": round(sum(1 for q in ps if q.half_at is not None) / trials, 3)}
            del PRESETS["_hunt"]
        res[sched_name]["hunt"] = hunt
        # free-form (drift) players: diversity, rarity, dilution, lobby overlap
        drift = [Player(random.Random(rng.random()), "drift").run(sched) for _ in range(trials * 2)]
        picks = Counter()
        for p in drift:
            picks.update(set(p.owned))
        total_players = len(drift)
        probs = [picks[i] / total_players for i in range(len(CARDS))]
        ent = -sum((c / sum(picks.values())) * math.log2(c / sum(picks.values())) for c in picks.values() if c)
        jac = []
        for _ in range(2000):
            x, y = rng.sample(drift, 2)
            a, b = set(x.owned), set(y.owned)
            jac.append(len(a & b) / max(1, len(a | b)))
        DRIFT[sched_name] = drift
        res[sched_name]["drift"] = {
            "p_hold_any_legendary": round(sum(1 for p in drift if any(RARITY[i] == 2 for i in p.owned)) / total_players, 3),
            "p_hold_2plus_legendary": round(sum(1 for p in drift if sum(RARITY[i] == 2 for i in p.owned.elements()) >= 2) / total_players, 3),
            "p_offer_shows_legendary": round(sum(p.legend_seen for p in drift) / sum(p.offers for p in drift), 4),
            "pick_entropy_bits": round(ent, 2), "pick_entropy_max_bits": round(math.log2(len(CARDS)), 2),
            "cards_never_or_rarely_held_lt1pct": sum(1 for q in probs if q < 0.01),
            "mean_pairwise_jaccard": round(statistics.fmean(jac), 3),
            "vocab_boosted_share_of_pool_end": vocab_dilution(drift),
            "most_held": [[CID[i], round(probs[i], 3)] for i in sorted(range(len(CARDS)), key=lambda i: -probs[i])[:8]],
        }
    out["schedules"] = res
    # mixed 8-player lobby: 3 low, 4 mid, 1 high (the only one taking bounty + boss)
    lob_stats = Counter()
    for _ in range(2000):
        lob = rng.sample(DRIFT["low_L6"], 3) + rng.sample(DRIFT["native_L8"], 4) + rng.sample(DRIFT["leader_L15"], 1)
        seen = Counter()
        for p in lob:
            seen.update(set(p.owned))
        lob_stats["legend_dup"] += any(v >= 2 for i, v in seen.items() if RARITY[i] == 2)
        lob_stats["any_dup_card"] += sum(1 for v in seen.values() if v >= 2)
        lob_stats["distinct_cards"] += len(seen)
        lob_stats["players_with_legend"] += sum(1 for p in lob if any(RARITY[i] == 2 for i in p.owned))
    out["lobby8_mixed"] = {"p_two_players_share_a_legendary": round(lob_stats["legend_dup"] / 2000, 3),
                           "mean_cards_held_by_2plus_players": round(lob_stats["any_dup_card"] / 2000, 1),
                           "mean_distinct_cards_in_lobby": round(lob_stats["distinct_cards"] / 2000, 1),
                           "mean_players_with_a_legendary": round(lob_stats["players_with_legend"] / 2000, 2)}
    return out


if __name__ == "__main__":
    trials = int(sys.argv[1]) if len(sys.argv) > 1 else 1000
    data = run(trials)
    (HERE / "a12_baseline.json").write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps({k: data[k] for k in ("commit", "pool", "opening_active")}, ensure_ascii=False, indent=1))

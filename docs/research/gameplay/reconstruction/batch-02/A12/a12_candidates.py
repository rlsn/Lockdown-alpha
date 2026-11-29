"""A12 phase 2: candidate draft rules (L2, EXPERIMENT only -- nothing here is a native rule).

Reuses a12_draft_sim (native-faithful baseline) and swaps one rule at a time, then the three packages in A12.md section 8.
Targets are B02-S1's 13 archetypes (A10-A11/card_ecology.json, extracted to s1_archetypes.json): half = a gate skill (when
the archetype has any) and at least half of its core cards; full = every core card. Offer counts per match use the same
three assumed schedules as the baseline.

Usage: python a12_candidates.py [trials_per_archetype]  -> a12_candidates.json
"""
from __future__ import annotations

import bisect
import itertools
import json
import math
import random
import statistics
import sys
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import a12_draft_sim as B  # noqa: E402

S1 = json.loads((HERE / "s1_archetypes.json").read_text(encoding="utf-8"))
AXIS = [S1["axis"][c] for c in B.CID]  # Q transform / C condition / N number (S1 judgement)
ARCH = {a["id"]: (a["gate"], a["core"]) for a in S1["archetypes"]}
PRIMARY = {"gatling": "agility", "mallet": "strength", "spell_engine": "brains", "spellblade": "brains",
           "control_chain": "brains", "artillery": "strength", "billiards": "strength", "dash": "agility",
           "shield": "thick_skin", "hedgehog": "thick_skin", "blood": "physique", "turf": "physique", "reaper": "strength"}

# ---- candidate vocabulary sources (V-A / V-B) ----
NOHIT = {"active_triple_combo", "active_desk_fan", "active_stare_down", "active_bail_out", "active_not_mad"}  # S1 §3.1 G8
STAT_KEYS = {"strength": ["crit", "kill"], "brains": ["skill_cast", "reaction", "idle"], "agility": ["attack_speed", "move_speed"],
             "physique": ["max_hp", "heal", "low_hp"], "thick_skin": ["armor", "damaged", "shield_break"]}
BROAD = {"area", "knockback", "element", "basic_hit", "range", "skill_cast", "skill_hit"}


def derived_skill_keys(a):
    ab = B.ABIL[a]
    keys = ["skill_cast"]
    if a not in NOHIT:
        keys.append("skill_hit")
    if ab["element"] != "none":
        keys.append("reaction")
    if "knockback" in ab["vocab"]:
        keys.append("wall_impact")
    if "shield" in ab["vocab"]:
        keys.append("shield_break")
    return B.mask(keys)


DERIVED = {a: derived_skill_keys(a) for a in B.ABIL}
BROAD_MASK = B.mask(BROAD)

# ---- candidate opening pools ----
WORKS_GATES = ["active_desk_fan", "active_flyer_trap", "active_cordon_tape"]
OPEN18 = B.OPENING + WORKS_GATES
HEDGEHOG_GATES = ["active_stare_down", "active_brace", "active_unplug"]  # S15 S16 S05 (A10-A11 §11.9)
OPEN21 = OPEN18 + HEDGEHOG_GATES
OPEN24 = list(B.ABIL)
FAMILY = {  # BUILD_INTEGRATION SKILL_CLASS (handler families)
    "fist": ["active_bail_out", "active_triple_combo"],
    "strike": ["active_elbow", "active_pants_down", "active_snark_bolt", "active_seethe", "active_calculus_drop",
               "active_hose_down", "active_zap", "active_cola_shake"],
    "guard": ["active_not_mad", "active_open_mic"],
    "move": ["active_charged_ram"],
    "works": ["active_quick_meeting", "active_school_bag"] + WORKS_GATES,
}
WORKS = B.WORKS | set(WORKS_GATES)

BASE_RULES = dict(opening="bucket", vocab="v0", track="t0", rarity="r0", agency=(), pivot="p0")


class Rules:
    def __init__(self, **kw):
        self.__dict__.update(BASE_RULES)
        self.__dict__.update(kw)


# --------------------------------------------------------------------------------------------------------------- draw rules
def factor(r, i, vocab):
    if r.vocab == "focus":
        narrow = bin(B.VMASK[i] & vocab & ~BROAD_MASK).count("1")
        if narrow >= 2:
            return 2.5
        if narrow == 1:
            return 1.6
        return 1.15 if B.VMASK[i] & vocab else 1.0
    return B.factor(i, vocab)


def rarity_weight(r, i, rests):
    w = B.WEIGHT[i]
    if r.rarity == "phased" and B.RARITY[i] > 0:
        w *= 1 + 0.5 * rests
    return w


def pool(r, vocab, actives, floor, rests, subset=None, key=None):
    out = []
    for i in range(len(B.CARDS)):
        if B.RARITY[i] < floor or (subset is not None and i not in subset) or not B.host_ok(i, actives):
            continue
        if key is not None and not B.VMASK[i] & key:
            continue
        out.append((i, rarity_weight(r, i, rests) * factor(r, i, vocab)))
    return out


Q_SET = {i for i, a in enumerate(AXIS) if a == "Q"}
NQ_SET = set(range(len(B.CARDS))) - Q_SET
N_SET = {i for i, a in enumerate(AXIS) if a == "N"}
QC_SET = set(range(len(B.CARDS))) - N_SET


def draw_from(rng, items, k, exclude=()):
    items = [(i, w) for i, w in items if i not in exclude]
    return B.draw(rng, items, k)


# --------------------------------------------------------------------------------------------------------------- the player
class Player(B.Player):
    def __init__(self, rng, rules, policy, target=None, pivot_at=None, pivot_to=None, shop_budget=0, stat=None):
        super().__init__(rng, policy, None, pivot_at, pivot_to, shop_budget)
        self.r = rules
        self.arch = target
        self.stat = stat or (PRIMARY[target] if target else rng.choice(list(STAT_KEYS)))
        self.rests = 0
        self.no_rare = 0
        self.pinned = None
        self.offer_no = 0
        self.points_rerolls = 0
        self.paid_left = 4 if "paid" in rules.agency else 0
        self.saw_works_opening = False

    # target helpers (S1 archetypes)
    def core(self):
        return [B.IDX[c] for c in ARCH[self.arch][1]] if self.arch else []

    def gates(self):
        return ARCH[self.arch][0] if self.arch else []

    def need(self):
        return Counter({i: 1 for i in self.core() if not self.owned[i]})

    def status(self):
        if not self.arch:
            return False, False
        g = self.gates()
        has = not g or any(a in self.actives for a in g)
        got = sum(1 for i in self.core() if self.owned[i])
        n = len(self.core())
        return has and got == n, has and got >= math.ceil(n / 2)

    def installed(self):
        cap = self.capacity()
        core = set(self.core())
        return sorted(self.owned.elements(), key=lambda i: (i not in core, -B.RARITY[i], i))[:cap]

    def vocab(self):
        v = B.build_vocab(self.installed(), self.actives)
        if self.r.vocab in ("skill", "skill_stat", "focus"):
            for a in self.actives:
                v |= DERIVED[a]
        if self.r.vocab in ("skill_stat", "focus") and self.level >= 3:
            v |= B.mask(STAT_KEYS[self.stat])
        return v

    def steer_key(self):
        keys = Counter(k for i in self.need() for k in B.CARDS[i]["vocab"])
        if not keys:
            return None
        return B.BIT[keys.most_common(1)[0][0]]

    # actives
    def opening_options(self):
        o = self.r.opening
        if o == "bucket":
            sets, probs = B.OPEN_DIST
            return list(self.rng.choices(sets, probs)[0])
        if o == "uniform18":
            return self.rng.sample(OPEN18, 3)
        if o == "uniform21":
            return self.rng.sample(OPEN21, 3)
        if o == "uniform24":
            return self.rng.sample(OPEN24, 3)
        if o == "family":
            fams = self.rng.sample(list(FAMILY), 3)
            return [self.rng.choice(FAMILY[f]) for f in fams]
        if o == "bucket4":
            sets, probs = B.OPEN_DIST
            base = list(self.rng.choices(sets, probs)[0])
            return base + [self.rng.choice([a for a in OPEN18 if a not in base])]
        raise ValueError(o)

    def on_active(self, ordinal):
        if ordinal == 1:
            opts = self.opening_options()
            self.saw_works_opening = bool(WORKS & set(opts))
        else:
            g = self.gates()
            lean_ad = B.A_AD[g[0]] if g else self.rng.random() < 0.5
            opts = B.draw_active(self.rng, ordinal, set(self.actives), lean_ad)
        if not opts:
            return
        if self.policy == "random" or not self.arch:
            pick = self.rng.choice(opts)
        else:
            g = self.gates()
            core_v = B.build_vocab(self.core(), [])
            pick = max(opts, key=lambda a: (a in g, bin(B.AMASK[a] & core_v).count("1"), self.rng.random()))
        if len(self.actives) < 3:
            self.actives.append(pick)
        elif self.arch and self.policy != "random" and pick in self.gates():
            drop = next((a for a in self.actives if a not in self.gates()), None)
            if drop:
                self.actives[self.actives.index(drop)] = pick

    # cards
    def draw_offer(self, source, key=None):
        r, v, acts = self.r, self.vocab(), self.actives
        floor = {"rare": 1, "legend": 2}.get(source, 0)
        size = 5 if source == "x5" else B.OFFER_SIZE
        if key is not None:
            p = pool(r, v, acts, floor, self.rests, key=key)
            if len(p) >= size:
                keyed = size - 1 if "steer2" in r.agency else size
                head = B.draw(self.rng, p, keyed)
                if keyed < size:
                    head += draw_from(self.rng, pool(r, v, acts, floor, self.rests), size - keyed, head)
                return head
        subset = None
        if r.track == "split":
            subset = QC_SET
        elif r.track == "alternate" and source == "base" and self.offer_no > 0:
            subset = Q_SET if self.offer_no % 2 == 1 else NQ_SET
        p = pool(r, v, acts, floor, self.rests, subset)
        if len(p) < size:
            p = pool(r, v, acts, floor, self.rests)
        pity = r.rarity == "pity" and self.no_rare >= 2 and floor == 0
        qslot = r.track == "q_slot" and floor == 0
        head = []
        if self.pinned is not None:
            head.append(self.pinned)
            self.pinned = None
        if pity:
            head += draw_from(self.rng, pool(r, v, acts, 1, self.rests, subset), 1, head)
        if qslot and not any(i in Q_SET for i in head):
            head += draw_from(self.rng, pool(r, v, acts, floor, self.rests, Q_SET), 1, head)
        return head + draw_from(self.rng, p, size - len(head), head)

    def see(self, opts):
        self.legend_seen += any(B.RARITY[i] == 2 for i in opts)
        if any(B.RARITY[i] >= 1 for i in opts):
            self.no_rare = 0
        else:
            self.no_rare += 1

    def on_card(self, source):
        opts = self.draw_offer(source)
        self.offers += 1
        self.offer_no += 1
        self.see(opts)
        if self.policy == "random":
            self.owned[self.rng.choice(opts)] += 1
            return
        if self.policy == "drift":
            v = self.vocab()
            self.owned[max(opts, key=lambda i: (bin(B.VMASK[i] & v).count("1"), B.RARITY[i], self.rng.random()))] += 1
            return
        need = self.need()
        hits = [i for i in opts if need[i]]
        while not hits and need:
            if self.rerolls > 0:
                self.rerolls -= 1
                self.rerolls_used += 1
            elif self.paid_left > 0:
                self.paid_left -= 1
                self.points_rerolls += 1
                self.points_spent += 1
            else:
                break
            opts = self.draw_offer(source, self.steer_key() if any(a.startswith("steer") for a in self.r.agency) else None)
            self.see(opts)
            hits = [i for i in opts if need[i]]
        if hits:
            hits.sort(key=lambda i: -B.RARITY[i])
            pick = hits[0]
            if "pin" in self.r.agency and len(hits) > 1:
                self.pinned = hits[1]
        else:
            cv = B.build_vocab(self.core(), [])
            pick = max(opts, key=lambda i: (bin(B.VMASK[i] & cv).count("1"), self.rng.random()))
        self.owned[pick] += 1

    def shelf(self):
        v = self.vocab()
        if self.r.track == "split":
            base = [(i, B.WEIGHT[i]) for i in N_SET]
        else:
            base = [(i, B.WEIGHT[i]) for i in range(len(B.CARDS))]
        out = []
        for slot in range(B.SHOP_SLOTS):
            weighted = [(i, w * (B.SHOP_VOCAB_W if slot < B.SHOP_VOCAB_SLOTS and B.VMASK[i] & v else 1.0)) for i, w in base
                        if i not in out]
            out += B.draw(self.rng, weighted, 1)
        if self.r.rarity == "showcase":
            legends = [(i, 1.0) for i in range(len(B.CARDS)) if B.RARITY[i] == 2 and i not in out]
            out += B.draw(self.rng, legends, 1)
        return out

    def on_rest(self, k):
        self.rerolls += B.REROLLS_PER_REST
        self.rests = k
        if self.policy != "target":
            return
        budget = self.shop_budget
        if self.r.pivot == "recycle":
            spare = [i for i in list(self.owned.elements()) if i not in set(self.core())]
            budget += len(spare)
        if self.r.pivot == "rest_offer":
            key = self.steer_key()
            if key is not None:
                self._take(self.draw_offer("x5", key))
        if self.r.pivot in ("tradein", "tradein1"):
            spare = [i for i in list(self.owned.elements()) if i not in set(self.core())]
            for _ in range(min(1 if self.r.pivot == "tradein1" else 2, len(spare) // 2)):
                key = self.steer_key()
                if key is None:
                    break
                for i in spare[:2]:
                    self.owned[i] -= 1
                    if self.owned[i] <= 0:
                        del self.owned[i]
                spare = spare[2:]
                self._take(self.draw_offer("base", key))
        if budget <= 0:
            return
        for _ in range(2):
            for i in self.shelf():
                price = 2 + B.RARITY[i]
                if self.need()[i] and price <= budget:
                    self.owned[i] += 1
                    budget -= price
                    if self.r.pivot != "recycle":  # recycled purchases are paid by sold cards, not own points
                        self.points_spent += price
            if not self.need():
                break

    def _take(self, opts):
        self.see(opts)
        need = self.need()
        hits = [i for i in opts if need[i]]
        if hits:
            self.owned[max(hits, key=lambda i: B.RARITY[i])] += 1
        else:
            cv = B.build_vocab(self.core(), [])
            self.owned[max(opts, key=lambda i: (bin(B.VMASK[i] & cv).count("1"), self.rng.random()))] += 1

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
                    self.arch = self.pivot_to
                    self.stat = PRIMARY[self.pivot_to]
                    self.formed_at = self.half_at = None
            self.mark()
        self.phase = 4
        self.mark()
        return self


# --------------------------------------------------------------------------------------------------------------- evaluation
def evaluate(rules, sched_name, trials, seed, shop_budget=0, detail=False):
    rng = random.Random(seed)
    sched = B.SCHEDULES[sched_name]
    res = {"half_by_F1": [], "half_by_F2": [], "half_final": [], "full_final": [], "points": []}
    by_arch, same_jac, works_open = {}, [], []
    for a in ARCH:
        ps = [Player(random.Random(rng.random()), rules, "target", a, shop_budget=shop_budget).run(sched) for _ in range(trials)]
        h = [p.half_at for p in ps]
        res["half_by_F1"].append(sum(1 for x in h if x is not None and x < 1) / trials)
        res["half_by_F2"].append(sum(1 for x in h if x is not None and x < 2) / trials)
        res["half_final"].append(sum(1 for x in h if x is not None) / trials)
        res["full_final"].append(sum(1 for p in ps if p.formed_at is not None) / trials)
        res["points"].append(statistics.fmean(p.points_spent for p in ps))
        works_open += [p.saw_works_opening for p in ps]
        by_arch[a] = round(res["half_final"][-1], 3)
        for _ in range(200):
            x, y = rng.sample(ps, 2)
            sx, sy = set(x.owned), set(y.owned)
            same_jac.append(len(sx & sy) / max(1, len(sx | sy)))
    out = {k: round(statistics.fmean(v), 3) for k, v in res.items()}
    out["p_opening_shows_works"] = round(statistics.fmean(works_open), 3)
    out["same_archetype_jaccard"] = round(statistics.fmean(same_jac), 3)
    if detail:
        out["by_archetype_half_final"] = by_arch
    # pivot: archetype A until R1, then B
    names = list(ARCH)
    ok = 0
    n = trials * 4
    for t in range(n):
        a = names[t % len(names)]
        b = rng.choice([x for x in names if x != a])
        ok += Player(random.Random(rng.random()), rules, "target", a, pivot_at=1, pivot_to=b,
                     shop_budget=shop_budget).run(sched).half_at is not None
    out["pivot_R1_half_final"] = round(ok / n, 3)
    # free-form drift players: diversity and rarity
    drift = [Player(random.Random(rng.random()), rules, "drift").run(sched) for _ in range(trials * 4)]
    jac = []
    for _ in range(3000):
        x, y = rng.sample(drift, 2)
        sx, sy = set(x.owned), set(y.owned)
        jac.append(len(sx & sy) / max(1, len(sx | sy)))
    picks = Counter()
    for p in drift:
        picks.update(set(p.owned))
    tot = sum(picks.values())
    out["drift_jaccard"] = round(statistics.fmean(jac), 3)
    out["drift_entropy_bits"] = round(-sum(c / tot * math.log2(c / tot) for c in picks.values()), 2)
    out["drift_hold_rare_plus"] = round(statistics.fmean(any(B.RARITY[i] >= 1 for i in p.owned) for p in drift), 3)
    out["drift_hold_legend"] = round(statistics.fmean(any(B.RARITY[i] == 2 for i in p.owned) for p in drift), 3)
    out["drift_q_cards_held"] = round(statistics.fmean(sum(1 for i in p.owned.elements() if i in Q_SET) for p in drift), 2)
    shares = []
    for p in drift[:400]:
        v = p.vocab()
        pl = pool(rules, v, p.actives, 0, 3)
        shares.append(sum(1 for i, _ in pl if B.VMASK[i] & v) / len(pl))
    out["vocab_boosted_share_end"] = round(statistics.fmean(shares), 3)
    return out


SINGLE = {
    "baseline": {},
    "O-A uniform18": dict(opening="uniform18"),
    "O-B family": dict(opening="family"),
    "O-C bucket4": dict(opening="bucket4"),
    "V-A skill keys": dict(vocab="skill"),
    "V-B skill+stat keys": dict(vocab="skill_stat"),
    "V-C focus": dict(vocab="focus"),
    "S-A q_slot": dict(track="q_slot"),
    "S-B alternate": dict(track="alternate"),
    "S-C split (chassis to shop)": dict(track="split"),
    "R-A pity": dict(rarity="pity"),
    "R-B phased": dict(rarity="phased"),
    "R-C showcase": dict(rarity="showcase"),
    "G-A pin": dict(agency=("pin",)),
    "G-B paid reroll": dict(agency=("paid",)),
    "G-C steer reroll": dict(agency=("steer",)),
    "P-A recycle": dict(pivot="recycle"),
    "P-B rest offer": dict(pivot="rest_offer"),
    "P-C trade-in": dict(pivot="tradein"),
}
PACKAGES = {
    "baseline": {},
    "K1 minimal": dict(opening="uniform18", vocab="skill_stat", rarity="pity", agency=("pin",)),
    "K2 guided": dict(opening="family", vocab="focus", track="q_slot", rarity="pity", pivot="rest_offer"),
    "K3 agency": dict(opening="uniform18", vocab="skill", rarity="showcase", agency=("steer", "paid"), pivot="tradein"),
    "K4' no trade-in": dict(opening="uniform18", vocab="focus", track="q_slot", rarity="pity", agency=("steer",)),
    "K4'' steer2 + trade-in x1": dict(opening="uniform18", vocab="focus", track="q_slot", rarity="pity", agency=("steer2",),
                                       pivot="tradein1"),
    "K5 recommended": dict(opening="uniform24", vocab="focus", track="q_slot", rarity="pity", agency=("steer",)),
    "K4 recommended": dict(opening="uniform18", vocab="focus", track="q_slot", rarity="pity", agency=("steer",), pivot="tradein"),
}


def main():
    trials = int(sys.argv[1]) if len(sys.argv) > 1 else 300
    out = {"trials_per_archetype": trials, "single_native_L8": {}, "packages": {}}
    for name, kw in SINGLE.items():
        out["single_native_L8"][name] = {"shop0": evaluate(Rules(**kw), "native_L8", trials, 11),
                                       "shop6": evaluate(Rules(**kw), "native_L8", trials, 12, shop_budget=6)}
        print(name, out["single_native_L8"][name]["shop0"], flush=True)
    for name, kw in PACKAGES.items():
        out["packages"][name] = {s: evaluate(Rules(**kw), s, trials, 21, shop_budget=6, detail=True) for s in B.SCHEDULES}
        print(name, {s: v["half_final"] for s, v in out["packages"][name].items()}, flush=True)
    (HERE / "a12_candidates.json").write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()

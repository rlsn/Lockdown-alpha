"""Offline balance model: same-level numbers from content.json, no engine.

    python -B Scripts/BalanceModel.py            # the full report (Markdown on stdout)
    python -B Scripts/BalanceModel.py --json     # the same numbers as JSON

What it models, each from the runtime's own formulas (the file and function are named beside each):
  - the five stats' projection (LDAttributeProjection: level HP amp, resist, attack speed, haste);
  - a blank skill's hit (LDCombatSourceRules::BlankScaleTermP2: every stat point feeds the blank, CARDS.SkillScale* per card);
  - the damage pipeline (LDTactical::EvaluateDamage: crit x factors x package, the shield before resistance, then resistance);
  - the momentum budget (LDMomentum) that bounds a skill rotation;
  - a duel between two stat spreads (time to kill, with stated hit shares);
  - the level-up card offer (LDProgression ProgressionDrawCardsWeighted), by Monte Carlo.
It is an estimate bench, not a verdict: hit shares are assumptions (HIT), and cards are read row by row, never simulated in
play. CheckOfflineContracts.check_balance holds the bounds this model was used to set.
"""

import argparse
import json
import random
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STATS = ("physique", "thick_skin", "strength", "brains", "agility")
# Assumed share of casts that land on a moving same-skill player, per delivery (sensitivity: see hit_sensitivity).
HIT = {"directional": 0.55, "ground": 0.5, "targeted": 0.95, "self": 0.6}
# Share of the fight a body can keep basic attacking (melee reach against a moving player).
BASIC_UPTIME = 0.55


def num(value):
    if isinstance(value, list):
        return [num(item) for item in value]
    return value["value"] if isinstance(value, dict) and "value" in value else value


class Model:
    def __init__(self, content):
        self.c = content
        self.p = {key: num(value) for key, value in content["parameters"].items()}
        self.per_point = {row["id"].replace("stat_", ""): {k: num(v) for k, v in row["per_point"].items()}
                          for row in content["stats"]}
        self.abilities = {row["id"]: row for row in content["abilities"]}

    # ---- stats (LDAttributeProjection) ----
    def stats(self, level, points):
        p, pp = self.p, self.per_point
        pts = {stat: points.get(stat, 0) for stat in STATS}
        base_hp = p["STAT.MaxHP.Base"] + p["STAT.MaxHP.PerLevel"] * (level - 1)
        amp = 1 + p["STAT.MaxHP.LevelAmpPerLevel"] * (level - 1)
        max_hp = (base_hp + pp["physique"]["MaxHPFlat"] * pts["physique"]) * amp
        agi_tier = (p["MILESTONE.AgilityTier2AttackSpeedRatio"] if pts["agility"] >= p["GROWTH.MilestoneTier2Points"] else 0) + (
            p["MILESTONE.AgilityTier3AttackSpeedRatio"] if pts["agility"] >= p["GROWTH.MilestoneTier3Points"] else 0)
        as_bonus = p["STAT.AttackSpeedPerLevelRatio"] * (level - 1) + pp["agility"]["AttackSpeedBonusRatio"] * pts["agility"] + agi_tier
        return {
            "level": level, "points": pts, "total_points": sum(pts.values()),
            "max_hp": max_hp, "bonus_hp": max_hp - base_hp * amp,
            "resist": p["STAT.Resist.Base"] + p["STAT.Resist.PerLevel"] * (level - 1) + pp["thick_skin"]["ResistFlat"] * pts["thick_skin"],
            "ad": p["STAT.AD.Base"] + p["STAT.AD.PerLevel"] * (level - 1) + pp["strength"]["ADFlat"] * pts["strength"],
            "ap": pp["brains"]["APFlat"] * pts["brains"],
            "crit": min(1.0, pp["strength"]["CritChanceBonusRatio"] * pts["strength"]),
            "attack_speed": min(p["STAT.AttackSpeed.Max"], p["STAT.BaseAttackSpeed"] * (1 + as_bonus)),
            "as_bonus": as_bonus,
            "haste": min(p["STAT.CooldownHaste.Max"], pp["brains"]["CooldownHasteFlat"] * pts["brains"]),
            "momentum_regen": pp["brains"]["MomentumRegenFlat"] * pts["brains"],
        }

    def mitigation(self, resist):
        return 100.0 / (100.0 + max(resist, 0))

    def ehp(self, s):
        return s["max_hp"] / self.mitigation(s["resist"])

    # ---- one blank cast before resistance (CompileRelease + BlankScaleTermP2) ----
    def blank_scale(self, s):
        key = {"physique": "Physique", "thick_skin": "ThickSkin", "strength": "Strength", "brains": "Brains", "agility": "Agility"}
        return sum(s["points"][stat] * self.p[f"SKILL.BlankScale{key[stat]}PerPoint"] for stat in STATS)

    def blank(self, ability_id, s):
        row = self.abilities[ability_id]
        damage = next(e for e in row["effects"] if e["op"] == "damage")
        grown = num(damage["base"]) * (1 + self.p["SKILL.BlankDamageGrowthPerLevel"] * (s["level"] - 1))
        return grown + num(damage["ap_ratio"]) * self.blank_scale(s)

    def cooldown(self, ability_id, s):
        return num(self.abilities[ability_id]["cooldown"]) * 100.0 / (100.0 + s["haste"])

    # ---- rotations ----
    def basic_dps(self, s):
        steps = self.p["COMBO.StepRatios"]
        per_hit = s["ad"] * sum(steps) / len(steps) * (1 + s["crit"] * (self.p["STAT.CritMultiplier"] - 1))
        return per_hit * s["attack_speed"]

    def momentum_income(self, s, skill_hits_per_sec, basic_share):
        p = self.p
        basic = p["MOMENTUM.BasicPerRefInterval"] / p["MOMENTUM.BasicRefIntervalSec"] * basic_share
        return p["MOMENTUM.CombatPerSec"] + s["momentum_regen"] + p["MOMENTUM.SkillHit"] * skill_hits_per_sec + basic

    def rotation(self, s, faces=("targeted", "ground", "directional"), hit=None, basic_uptime=BASIC_UPTIME):
        """Sustained pre-resistance damage per second of a Q/W/E blank rotation with basics, momentum-bounded."""
        hit = hit or HIT
        casts = []
        for slot, face in zip("qwe", faces):
            ability_id = f"craft_{slot}_{face}"
            casts.append((1.0 / self.cooldown(ability_id, s), num(self.abilities[ability_id]["momentum_cost"]),
                          self.blank(ability_id, s), hit[face]))
        spend = sum(rate * cost for rate, cost, _, _ in casts)
        hits = sum(rate * share for rate, _, _, share in casts)
        income = self.momentum_income(s, hits, basic_uptime)
        throttle = min(1.0, income / spend) if spend > 0 else 1.0
        skill = sum(rate * damage * share for rate, _, damage, share in casts) * throttle
        basic = self.basic_dps(s) * basic_uptime
        return {"skill": skill, "basic": basic, "total": skill + basic, "throttle": throttle, "spend": spend, "income": income}

    def ttk(self, attacker, defender, **kwargs):
        return self.ehp(defender) / self.rotation(attacker, **kwargs)["total"]

    # ---- reports ----
    def spreads(self, level):
        budget = int(self.p["GROWTH.OpeningPoints"] + self.p["GROWTH.PointsPerLevel"] * (level - 1))
        out = {"even": {stat: budget // 5 for stat in STATS}}
        for stat in STATS:
            out[stat] = {stat: budget}
        out["brains+physique"] = {"brains": budget // 2, "physique": budget - budget // 2}
        out["strength+agility"] = {"strength": budget // 2, "agility": budget - budget // 2}
        out["physique+agility"] = {"physique": budget // 2, "agility": budget - budget // 2}
        out["thick+strength"] = {"thick_skin": budget // 2, "strength": budget - budget // 2}
        return budget, out

    def attribute_matrix(self, level):
        """Marginal value of one more point on top of an even spread and on top of a full stack of that stat."""
        budget, spreads = self.spreads(level)
        rows = []
        for stat in STATS:
            for label, base in (("even spread", spreads["even"]), ("all in this stat", spreads[stat])):
                before = self.stats(level, base)
                after = self.stats(level, {**base, stat: base.get(stat, 0) + 1})
                rot_b, rot_a = self.rotation(before), self.rotation(after)
                rows.append({
                    "stat": stat, "from": label, "points_in_stat": base.get(stat, 0),
                    "skill_dps": (rot_a["skill"] / rot_b["skill"] - 1) * 100,
                    "basic_dps": (rot_a["basic"] / rot_b["basic"] - 1) * 100,
                    "total_dps": (rot_a["total"] / rot_b["total"] - 1) * 100,
                    "ehp": (self.ehp(after) / self.ehp(before) - 1) * 100,
                    # Duel power: dps x ehp is what decides a straight fight; its growth is the point's combat value.
                    "duel_power": (rot_a["total"] * self.ehp(after) / (rot_b["total"] * self.ehp(before)) - 1) * 100,
                })
        return rows

    def stack_power(self, level):
        """Each single-stat stack's dps x raw-damage-to-kill against the even spread's (1.0 = the even spread)."""
        _, spreads = self.spreads(level)
        even = self.stats(level, spreads["even"])
        base = self.rotation(even)["total"] * self.ehp(even)
        return {stat: self.rotation(s)["total"] * self.ehp(s) / base for stat in STATS for s in [self.stats(level, spreads[stat])]}

    def duel_matrix(self, level):
        _, spreads = self.spreads(level)
        bodies = {name: self.stats(level, points) for name, points in spreads.items()}
        table = {}
        for a, sa in bodies.items():
            table[a] = {}
            for b, sb in bodies.items():
                mine, theirs = self.ttk(sa, sb), self.ttk(sb, sa)
                table[a][b] = theirs / mine  # > 1: a kills b first
        score = {a: sum(1 for b in table[a] if b != a and table[a][b] > 1.05) for a in table}
        return bodies, table, score

    def slot_table(self, level, points):
        s = self.stats(level, points)
        rows = []
        for ability_id, row in self.abilities.items():
            slot, face = ability_id.split("_")[1:3]
            damage, cooldown, cost = self.blank(ability_id, s), self.cooldown(ability_id, s), num(row["momentum_cost"])
            rows.append({"id": ability_id, "slot": slot, "face": face, "damage": damage, "cooldown": cooldown, "cost": cost,
                         "dps": damage / cooldown, "per_momentum": damage / cost, "realized_dps": damage / cooldown * HIT[face]})
        return rows

    def card_scale_terms(self, s):
        p = self.p
        return {
            "strength": p["CARDS.SkillScaleStrengthAD"] * s["ad"],
            "brains": p["CARDS.SkillScaleBrainsAP"] * s["ap"],
            "physique": p["CARDS.SkillScalePhysiqueMaxHP"] * s["max_hp"],
            "thick_skin": p["CARDS.SkillScaleThickSkinResist"] * s["resist"],
            "agility": p["CARDS.SkillScaleAgilityAttackSpeed"] * s["as_bonus"],
        }

    def card_rows(self, level):
        """Each card's readable rows as a share of a level blank Q hit, for a body all in on the card's stat."""
        budget, _ = self.spreads(level)
        growth = 1 + self.p["SKILL.GrowthPerLevel"] * (level - 1)
        out = []
        for card in self.c["cards"]:
            stat = card["stat"].replace("stat_", "")
            s = self.stats(level, {stat: budget})
            blank = self.blank("craft_q_directional", s)
            added, shield, heal, notes = 0.0, 0.0, 0.0, []
            for e in card["effects"]:
                op = e["op"]
                if op == "damage":
                    added += (num(e.get("base", 0)) * growth + num(e.get("ad_ratio", 0)) * s["ad"] + num(e.get("ap_ratio", 0)) * s["ap"]
                              + num(e.get("max_hp_ratio", 0)) * s["bonus_hp"] + num(e.get("resist_ratio", 0)) * s["resist"])
                elif op == "shield":
                    shield += (num(e.get("base", 0)) * growth + num(e.get("ap_ratio", 0)) * s["ap"]
                               + num(e.get("resist_ratio", 0)) * s["resist"] + num(e.get("max_hp_ratio", 0)) * s["max_hp"])
                elif op == "heal":
                    heal += num(e.get("base", 0)) * growth + num(e.get("max_hp_ratio", 0)) * s["max_hp"]
                elif op in ("auto_recast",):
                    notes.append(f"repeat x{num(e['damage_ratio'])}")
                elif op == "rapid_fire":
                    notes.append(f"+{num(e['ratio']) * (e['count'] - 1):.2f}..{num(e['ratio']) * (e['max_count'] - 1):.2f} casts")
            has_damage = any(e["op"] == "damage" for e in card["effects"]) or card["form"] == "build"
            scale = self.card_scale_terms(s)[stat] if card["form"] == "build" else 0.0
            out.append({"id": card["id"], "stat": stat, "form": card["form"],
                        "added_share": added / blank, "scale_share": scale / blank if has_damage else 0.0,
                        # A shield drains before resistance, so it is worth its points of raw damage; a heal is worth its
                        # points divided by the body's mitigation.
                        "shield_raw_share": shield / self.ehp(s), "heal_raw_share": heal / self.mitigation(s["resist"]) / self.ehp(s),
                        "notes": notes})
        return out

    def burst_ceiling(self, level):
        """The worst stacked single hit: crit x release growth cap x the distinct factor sources on one E cast."""
        budget, _ = self.spreads(level)
        s = self.stats(level, {"brains": budget})
        blank = self.blank("craft_e_directional", s)
        cards = {c["id"]: c for c in self.c["cards"]}

        def effect(card, op):
            return next(e for e in cards[card]["effects"] if e["op"] == op)

        factors = {
            "setup_mark": 1 + num(effect("card_setup_line", "setup_mark")["ratio"]),
            "recent_cast_amp x2": 1 + 2 * num(effect("card_combo_chain", "recent_cast_amp")["ratio"]),
            "idle_charge": 1 + effect("card_charge_up", "idle_charge")["max_stacks"] * num(effect("card_charge_up", "idle_charge")["ratio"]),
            "flight": 1 + self.p["SKILL.FlightDamageCap"],
        }
        product = 1.0
        for value in factors.values():
            product *= value
        crit, package = self.p["STAT.CritMultiplier"], 3.0
        total = blank * crit * package * product
        tank = self.stats(level, {"physique": budget})
        return {"blank": blank, "crit": crit, "package": package, "factors": factors, "factor_product": product,
                "hit_before_resist": total, "tank_raw_to_kill": self.ehp(tank), "share_of_tank": total / self.ehp(tank)}

    # ---- the card offer (ProgressionDrawCardsWeighted), simplified: every card is a candidate ----
    def offer_sim(self, trials=4000, seed=7):
        rng = random.Random(seed)
        p = self.p
        cards = self.c["cards"]
        ids = [c["id"] for c in cards]
        vocab = {c["id"]: set(c.get("vocab", [])) for c in cards}
        recipes = [(r["id"], {k["card"]: k["copies"] for k in r["cards"]}) for r in self.c["recipes"]]
        vocab_w, score_w = p["CARDS.VocabWeight"], p["CARDS.OfferScoreWeight"]
        level_offers = int(p["progression_max"] // p["CARDS.OfferEveryLevels"])
        rest_offers = 4 * int(p["REST.BuildOffers"] + p["REST.MechanismOffers"])
        offers_per_match = level_offers + rest_offers
        rerolls = int(p["CARDS.FreeRerolls"] + 4 * p["CARDS.RerollsPerRest"])
        shop_slots = 4 * int(p["SHOP.CardSlots"])

        def draw(held_vocab, size):
            pool, out = list(ids), []
            for slot in range(size):
                weights = []
                for card in pool:
                    shared = len(vocab[card] & held_vocab)
                    if slot == 0:
                        weights.append(1 + score_w * shared)
                    elif slot == 1:
                        weights.append(1 + score_w * len(vocab[card] - held_vocab))
                    else:
                        weights.append(vocab_w * 1.5 if shared >= 2 else vocab_w if shared == 1 else 1.0)
                pick = rng.choices(range(len(pool)), weights)[0]
                out.append(pool.pop(pick))
            return out

        def chase(target):
            """Take every offered piece of the target recipe; reroll an offer without one while rerolls last."""
            need, held, held_vocab, left = dict(target), {}, set(), rerolls
            for _ in range(offers_per_match):
                shown = draw(held_vocab, int(p["CARDS.OfferSize"]))
                if not any(need.get(card, 0) > held.get(card, 0) for card in shown) and left > 0:
                    left -= 1
                    shown = draw(held_vocab, int(p["CARDS.OfferSize"]))
                wanted = [card for card in shown if need.get(card, 0) > held.get(card, 0)]
                pick = wanted[0] if wanted else rng.choice(shown)
                held[pick] = held.get(pick, 0) + 1
                held_vocab |= vocab[pick]
            for card in rng.sample(ids, min(shop_slots, len(ids))):  # the rest shops' shelves
                if need.get(card, 0) > held.get(card, 0):
                    held[card] = held.get(card, 0) + 1
            return all(held.get(card, 0) >= copies for card, copies in need.items()), held

        rates = []
        for name, need in recipes:
            runs = max(200, trials // len(recipes))
            rates.append((name, sum(need.values()), sum(chase(need)[0] for _ in range(runs)) / runs))
        # A player who chases nothing: how many recipes does a random take complete?
        accidental = 0
        runs = trials // 4
        for _ in range(runs):
            _, held = chase({})
            accidental += any(all(held.get(card, 0) >= copies for card, copies in need.items()) for _, need in recipes)
        one_card = 1 - (1 - int(p["CARDS.OfferSize"]) / len(ids)) ** (offers_per_match + rerolls)
        return {"offers_per_match": offers_per_match, "rerolls": rerolls, "pool": len(ids),
                "see_one_named_card": one_card, "recipe_rates": rates, "any_recipe_by_chance": accidental / runs}


def report(model, as_json=False):
    data = {}
    for level in (8, 16):
        bodies, table, score = model.duel_matrix(level)
        data[level] = {
            "attribute_matrix": model.attribute_matrix(level),
            "bodies": {name: {"dps": model.rotation(s), "ehp": model.ehp(s), "max_hp": s["max_hp"], "resist": s["resist"]}
                       for name, s in bodies.items()},
            "duel": table, "duel_wins": score,
            "slots": model.slot_table(level, model.spreads(level)[1]["even"]),
            "cards": model.card_rows(level),
            "burst": model.burst_ceiling(level),
        }
    data["offers"] = model.offer_sim()
    if as_json:
        print(json.dumps(data, ensure_ascii=False, indent=1, default=str))
        return data
    out = []
    for level in (8, 16):
        d = data[level]
        out.append(f"## L{level}\n\n### Attribute value: +1 point (percent gain)\n")
        out.append("| stat | from | skill dps | basic dps | total dps | ehp | duel power |\n|---|---|---:|---:|---:|---:|---:|")
        for r in d["attribute_matrix"]:
            out.append(f"| {r['stat']} | {r['from']} ({r['points_in_stat']}) | {r['skill_dps']:.2f} | {r['basic_dps']:.2f} | "
                       f"{r['total_dps']:.2f} | {r['ehp']:.2f} | {r['duel_power']:.2f} |")
        out.append("\n### Stat spreads: sustained dps (before resistance), raw damage to kill, duel wins\n")
        out.append("| spread | skill | basic | total | momentum throttle | raw to kill | dps x ehp (vs even) | wins of 9 |\n|---|---:|---:|---:|---:|---:|---:|---:|")
        even = d["bodies"]["even"]
        for name, b in d["bodies"].items():
            power = b["dps"]["total"] * b["ehp"] / (even["dps"]["total"] * even["ehp"])
            out.append(f"| {name} | {b['dps']['skill']:.0f} | {b['dps']['basic']:.0f} | {b['dps']['total']:.0f} | "
                       f"{b['dps']['throttle']:.2f} | {b['ehp']:.0f} | {power:.2f} | {d['duel_wins'][name]} |")
        out.append("\n### Blank skills at an even spread\n")
        out.append("| ability | damage | cooldown | cost | dps | per momentum | realized dps |\n|---|---:|---:|---:|---:|---:|---:|")
        for r in d["slots"]:
            out.append(f"| {r['id']} | {r['damage']:.0f} | {r['cooldown']:.2f} | {r['cost']} | {r['dps']:.1f} | "
                       f"{r['per_momentum']:.1f} | {r['realized_dps']:.1f} |")
        b = d["burst"]
        out.append(f"\n### Stacked single hit\n\nblank E {b['blank']:.0f} x crit {b['crit']} x release cap {b['package']} x factors "
                   f"{b['factor_product']:.2f} = {b['hit_before_resist']:.0f} before resistance; a full-physique body takes "
                   f"{b['tank_raw_to_kill']:.0f} to kill ({b['share_of_tank'] * 100:.0f}%).\n")
        out.append("### Cards: rows as a share of a blank Q hit (body all in on the card's stat)\n")
        out.append("| card | stat | added damage | per-card scale | shield (share of raw to kill) | heal (share of raw to kill) |\n|---|---|---:|---:|---:|---:|")
        for r in d["cards"]:
            if r["added_share"] or r["shield_raw_share"] or r["heal_raw_share"]:
                out.append(f"| {r['id']} | {r['stat']} | {r['added_share'] * 100:.0f}% | {r['scale_share'] * 100:.0f}% | "
                           f"{r['shield_raw_share'] * 100:.1f}% | {r['heal_raw_share'] * 100:.1f}% |")
        out.append("")
    o = data["offers"]
    out.append(f"## Card offers\n\n{o['offers_per_match']} offers of 3 and {o['rerolls']} rerolls a match from {o['pool']} cards. "
               f"Seeing one named card at least once: {o['see_one_named_card'] * 100:.0f}%. Completing some recipe without trying: "
               f"{o['any_recipe_by_chance'] * 100:.0f}%.\n")
    rates = sorted(o["recipe_rates"], key=lambda row: row[2])
    by_size = {}
    for _, size, rate in rates:
        by_size.setdefault(size, []).append(rate)
    for size, values in sorted(by_size.items()):
        out.append(f"- recipes of {size} cards when chased from the start: {min(values) * 100:.0f}%..{max(values) * 100:.0f}% "
                   f"(mean {sum(values) / len(values) * 100:.0f}%)")
    print("\n".join(out))
    return data


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    content = json.loads((args.root / "SourceData/Demo/content.json").read_text(encoding="utf-8-sig"))
    content["parameters"]["progression_max"] = content["progression"]["max_level"]
    report(Model(content), args.json)
    return 0


if __name__ == "__main__":
    sys.exit(main())

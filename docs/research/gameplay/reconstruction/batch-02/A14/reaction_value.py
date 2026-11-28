"""A14 reaction value model (evidence level L1: closed-form derivation from SourceData/Demo/content.json).

Compares reaction damage R with a basic hit and a representative skill hit for AD and AP stat lines at L1/L8/L16,
and estimates what a body-slot tier-III medal (one self-triggered reaction per basic hit from combo step 2) adds.
Run from the repository root:
    python -B docs/research/gameplay/reconstruction/batch-02/A14/reaction_value.py
Writes reaction_value.json next to this script.
"""
import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[6]
OUT = pathlib.Path(__file__).with_name("reaction_value.json")


def v(params, key):
    value = params[key]
    return value["value"] if isinstance(value, dict) else value


def main():
    content = json.loads((ROOT / "SourceData/Demo/content.json").read_text(encoding="utf-8"))
    p = content["parameters"]
    ad_base, ad_lvl = v(p, "STAT.AD.Base"), v(p, "STAT.AD.PerLevel")
    res_base, res_lvl = v(p, "STAT.MagicResist.Base"), v(p, "STAT.MagicResist.PerLevel")
    hp_base, hp_lvl = v(p, "STAT.MaxHP.Base"), v(p, "STAT.MaxHP.PerLevel")
    r_base, r_lvl, r_ap = v(p, "COMBAT.ReactionBase"), v(p, "COMBAT.ReactionPerLevel"), v(p, "COMBAT.ReactionAPRatio")
    tier2 = v(p, "MEDAL.Tier2ReactionBonusRatio")
    combo = [0.9, 0.9, 1.3]  # COMBO.StepRatios (CONTENT_AND_BALANCE §3.2.1)
    stat = {s["id"]: s["per_point"] for s in content["stats"]}

    def per_point(stat_id, key):
        value = stat[stat_id][key]
        return value["value"] if isinstance(value, dict) else value

    ad_per = per_point("stat_strength", "ADFlat")
    ap_per = per_point("stat_brains", "APFlat")
    hose = next(a for a in content["abilities"] if a["id"] == "active_hose_down")
    dmg = next(e for e in hose["effects"] if e["op"] == "damage")
    hose_base, hose_ap = dmg["base"]["value"], dmg["ap_ratio"]["value"]
    # Reaction table multiples on the primary target (CONTENT_AND_BALANCE §4.4).
    multiples = {"fog": 1.0, "overload": 1.5, "melt": 2.0, "methane": 1.5, "conduct": 1.5, "freeze": 1.0,
                 "ferment": 1.0, "shatter": 1.0, "corrode": 1.0, "frostbite": 1.0}
    rows = []
    for level in (1, 8, 16):
        points = 3 + 3 * (level - 1)  # GROWTH.OpeningPoints + PointsPerLevel
        half = points // 2  # half the points into the main stat, the rest elsewhere
        g = 1 + 0.04 * (level - 1)
        rank_base, rank_ratio = (1, 1) if level < 6 else ((1.35, 1.25) if level < 12 else (1.7, 1.5))
        resist = res_base + res_lvl * (level - 1)
        mitig = 100 / (100 + resist)
        hp = hp_base + hp_lvl * (level - 1)
        for build, ad_pts, ap_pts in (("AD", half, 0), ("AP", 0, half)):
            ad = ad_base + ad_lvl * (level - 1) + ad_pts * ad_per
            ap = ap_pts * ap_per
            r = r_base + r_lvl * (level - 1) + r_ap * ap
            # Candidate: adaptive R (like adaptive skills): 0.25 x max(AP, 1.4 x bonus AD).
            bonus_ad = ad_pts * ad_per
            r_adaptive = r_base + r_lvl * (level - 1) + r_ap * max(ap, 1.4 * bonus_ad)
            basic = ad * sum(combo) / len(combo) * mitig
            skill = (hose_base * g * rank_base + hose_ap * rank_ratio * ap) * mitig
            r_hit = r * mitig
            # Body tier-III medal: steps 2 and 3 of every combo self-trigger one reaction (1.0-2.0 R, mean of table) with
            # the tier-II bonus; basic attack speed 0.75/s, so 2/3 of hits react.
            mean_multiple = sum(multiples.values()) / len(multiples)
            medal3_per_hit = r_hit * mean_multiple * (1 + tier2) * 2 / 3
            rows.append({
                "level": level, "build": build, "AD": round(ad, 1), "AP": round(ap, 1), "R_raw": round(r, 1),
                "R_after_MR": round(r_hit, 1), "R_pct_target_hp": round(100 * r_hit / hp, 1),
                "basic_hit_after_armor": round(basic, 1), "S09_hit_after_MR": round(skill, 1),
                "R_over_basic": round(r_hit / basic, 2), "R_over_S09": round(r_hit / skill, 2),
                "body_medal3_extra_vs_basic_pct": round(100 * medal3_per_hit / basic, 0),
                "R_adaptive_over_basic": round(r_adaptive * mitig / basic, 2),
            })
    OUT.write_text(json.dumps(rows, ensure_ascii=False, indent=1), encoding="utf-8")
    header = list(rows[0].keys())
    print(" | ".join(header))
    for row in rows:
        print(" | ".join(str(row[k]) for k in header))


if __name__ == "__main__":
    main()

"""A13 属性点边际收益、关键石折点、商店买牌机会成本（L1 解析模型，只读 content.json）。

模型（全部假设写在 ASSUME，结论只在这些假设内成立）：
- 对决强度 P = 输出 DPS × 有效生命 EHP（同级镜像对手，均衡加点）。dlnP 即“这一点让对决 TTK 比改善多少”。
- 输出 = 普攻（攻速 × AD × 连击均值 × 暴击 × 在射程比例）+ 3 个技能（单次伤害 /（急速后冷却 + 出手等待 τ））。
- τ=0 为“一转好就放”上限，τ=4 为原生 AI 校准节奏（MOMENTUM_RESEARCH §2）。
- 不建模：走位、命中率差异、控制、移速、治疗来源（除注明的关键石样例）、劲与强化。
用法：python -B a13_stats.py → a13_stats.json + 控制台表
"""
from __future__ import annotations

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[6]
CONTENT = json.loads((ROOT / "SourceData" / "Demo" / "content.json").read_text(encoding="utf-8"))
AB = {a["id"]: a for a in CONTENT["abilities"]}
STATS = ["phy", "skin", "str", "brn", "agi"]
NAMES = {"phy": "体格", "skin": "脸皮", "str": "力道", "brn": "脑力", "agi": "身手"}

ASSUME = {
    "basic_uptime": 0.6,          # 普攻在射程内的时间比例（与 B01 auto_empower_sim 一致）
    "skill_hit": 0.75,            # 技能命中率
    "combo_mean": (0.9 + 0.9 + 1.3) / 3,
    "cc_uptime": 0.35,            # 力道关键石：目标处于减速/减攻速/击退/硬控的时间比例
    "enemy_cur_hp_ratio": 0.6,    # 力道关键石：4% 当前生命的平均当前生命比例
    "dash_period_s": 12.0,        # 身手关键石：交战中 D 的使用周期（9s 冷却 + 3s 等待，B01 TAU_DASH）
    "dash_followup_p": 0.8,       # 冲刺后 3s 内打出强化普攻的概率
    "enemy_hit_s": 1.0,           # 脸皮关键石：对手每秒约一次直接伤害事件
    "reactions_per_cast": 0.5,    # 脑力关键石：元素构筑每次释放引发反应的概率
    "lifesteal": 0.15,            # 体格关键石样例：Y17 普攻吸血
}

ARCH = {
    # 名称, 技能, 默认加点比例（主/副）
    "ad_basic": ("力道普攻·拳", ["active_elbow", "active_pants_down", "active_bail_out"], {"str": 0.5, "agi": 0.3, "phy": 0.2}),
    "ap_caster": ("脑力技能·攻", ["active_seethe", "active_zap", "active_hose_down"], {"brn": 0.6, "phy": 0.25, "skin": 0.15}),
    "tank": ("体格脸皮·守", ["active_not_mad", "active_open_mic", "active_charged_ram"], {"phy": 0.45, "skin": 0.35, "str": 0.2}),
}


def v(x, d=0.0):
    return float(x.get("value", d)) if isinstance(x, dict) else (float(x) if x is not None else d)


def ranks_at(level):
    sp = sum(1 for lv in (3, 6, 9, 12, 15) if level >= lv)
    r = [1, 1, 1]
    for i in (0, 0, 1, 1, 2, 2):
        if sp and r[i] < 3:
            r[i] += 1
            sp -= 1
    return r


def project(level, pts):
    k = level - 1
    g = lambda s: pts.get(s, 0)
    arm = 18 + 2 * k + 3.5 * g("skin")
    return {
        "hp": 860 + 125 * k + 70 * g("phy"), "arm": arm,
        "ad": 70 + 3.2 * k + 3.5 * g("str"), "bad": 3.5 * g("str"),
        "crit": min(1.0, 0.006 * g("str")), "ap": 6.0 * g("brn"), "haste": 1.0 * g("brn"),
        "as": min(5.0, 0.85 * (1 + 0.02 * k + 0.02 * g("agi"))), "level": level,
    }


def skill_dmg(aid, st, rank):
    G = 1 + 0.04 * (st["level"] - 1)
    rb, rr = [1, 1.35, 1.7][rank - 1], [1, 1.25, 1.5][rank - 1]
    tot = 0.0
    for e in AB[aid]["effects"]:
        if e.get("op") not in ("damage", "zone_damage", "empower_basic") or "base" not in e:
            continue
        adapt = v(e.get("adaptive_ratio"))
        astat = st["bad"] if st["bad"] * 1.4 >= st["ap"] else st["ap"]
        dmg = v(e["base"]) * G * rb + rr * (v(e.get("ad_ratio")) * st["ad"] + v(e.get("ap_ratio")) * st["ap"] + adapt * astat)
        if e["op"] == "zone_damage":
            dmg *= 3  # 约 3 跳
        if e["op"] == "empower_basic":
            dmg *= int(e.get("charges", 1))
        tot += dmg
    return tot


def dps(arch, st, tau, enemy_arm, extra_haste=0.0):
    _, skills, _ = ARCH[arch]
    red = 100 / (100 + enemy_arm)
    basic = st["as"] * st["ad"] * ASSUME["combo_mean"] * (1 + st["crit"]) * ASSUME["basic_uptime"]
    sk = 0.0
    for aid, rk in zip(skills, ranks_at(st["level"])):
        cd = max(0.3, v(AB[aid]["cooldown"]) * 100 / (100 + st["haste"] + extra_haste))
        sk += skill_dmg(aid, st, rk) * ASSUME["skill_hit"] / (cd + tau)
    return (basic + sk) * red, basic * red, sk * red


def base_alloc(arch, level):
    total = 3 * level
    mix = ARCH[arch][2]
    pts = {s: int(total * f) for s, f in mix.items()}
    first = max(mix, key=mix.get)
    pts[first] += total - sum(pts.values())
    return pts


def power(arch, level, pts, tau, keystones=False):
    st = project(level, pts)
    enemy = project(level, base_alloc(arch, level))
    d, b, s = dps(arch, st, tau, enemy["arm"])
    ehp = st["hp"] * (100 + st["arm"]) / 100
    if keystones:
        d, ehp = apply_keystones(arch, st, pts, d, b, s, ehp, tau, enemy)
    return d * ehp, d, ehp


def apply_keystones(arch, st, pts, d, b, s, ehp, tau, enemy):
    A = ASSUME
    red = 100 / (100 + enemy["arm"])
    if pts.get("str", 0) >= 18:
        d *= 1 + 0.14 * A["cc_uptime"]
        rate = min(st["as"] / 3 + st["as"] * st["crit"] * 2 / 3, 1 / 1.5) * A["basic_uptime"]
        d += rate * 0.04 * A["enemy_cur_hp_ratio"] * enemy["hp"] * red
    if pts.get("agi", 0) >= 18:
        period = A["dash_period_s"] - 9 * 0.4
        d += A["dash_followup_p"] * (35 + 0.45 * st["ad"]) * red / period
    if pts.get("brn", 0) >= 18:
        # 每次释放 0.5 次反应，每次反应让 3 个技能各 -1s：冷却缩短折算为额外急速
        _, skills, _ = ARCH[arch]
        casts = sum(1 / (max(0.3, v(AB[a]["cooldown"]) * 100 / (100 + st["haste"])) + tau) for a in skills)
        cut_per_s = casts * A["reactions_per_cast"] * 1.0  # 每秒总共减掉的冷却秒数（每个技能）
        frac = min(0.6, cut_per_s / 3)  # 每个技能每秒被减的冷却份额
        d += s * frac / max(0.05, 1 - frac) * (1 if tau == 0 else 0.4)
    if pts.get("skin", 0) >= 18:
        enemy_d, _, _ = dps(arch, enemy, tau, st["arm"])
        hit = enemy_d / A["enemy_hit_s"]
        guard = max(45, 0.22 * hit) if hit >= 30 else 0
        ehp *= enemy_d / max(1e-6, enemy_d - guard / 5)
    if pts.get("phy", 0) >= 18:
        heal = b * A["lifesteal"] if arch == "ad_basic" else 0.0
        shield = min(heal * 4 * 0.5, 0.12 * st["hp"]) / 4  # 每 4s 内置冷却，护盾/秒
        enemy_d, _, _ = dps(arch, enemy, tau, st["arm"])
        ehp *= enemy_d / max(1e-6, enemy_d - shield)
    return d, ehp


def marginal_curve(arch, level, tau, stat, upto=40, keystones=True):
    base = base_alloc(arch, level)
    base[stat] = 0
    rows = []
    # 把该属性从 0 加到 upto，其余属性保持；对比“同一点数加到其余属性的平均边际”
    for n in range(0, upto + 1):
        pts = dict(base)
        pts[stat] = n
        p0, _, _ = power(arch, level, pts, tau, keystones)
        pts[stat] = n + 1
        p1, _, _ = power(arch, level, pts, tau, keystones)
        rows.append(round(100 * (p1 / p0 - 1), 2))
    return rows


def keystone_point_equiv(arch, level, tau, stat):
    """关键石价值折算成同属性的普通点数：在 18 点处，关键石带来的 ΔlnP / 第 17→18 点不含关键石的边际。"""
    pts = base_alloc(arch, level)
    pts[stat] = 18
    with_ks, _, _ = power(arch, level, pts, tau, True)
    without, _, _ = power(arch, level, pts, tau, False)
    # 以“此时最优的一个普通点”为单位（与商店价格同一口径），而不是同属性的一点
    per_point = max(power(arch, level, {**pts, s: pts.get(s, 0) + 1}, tau, False)[0] / without - 1 for s in STATS)
    return round((with_ks / without - 1) / per_point, 1), round(100 * (with_ks / without - 1), 1)


def best_alloc_greedy(arch, level, tau, total, keystones=True, lookahead=18):
    """贪心 + 关键石前瞻：每步比较“加 1 点”与“把某属性一次补到 18”的平均每点收益。"""
    pts = {s: 0 for s in STATS}
    left = total
    while left > 0:
        p0, _, _ = power(arch, level, pts, tau, keystones)
        best, gain, step = None, -1.0, 1
        for s in STATS:
            for k in {1, min(left, max(1, 18 - pts[s]))}:
                if k > lookahead:
                    continue
                q = dict(pts); q[s] += k
                p1, _, _ = power(arch, level, q, tau, keystones)
                g = (p1 / p0) ** (1 / k) - 1
                if g > gain:
                    best, gain, step = s, g, k
        pts[best] += step
        left -= step
    return pts


def card_point_equiv(arch, level, tau):
    """几张数值牌在给定构筑上值多少属性点（同一 P 指标）。"""
    pts = base_alloc(arch, level)
    p0, d0, e0 = power(arch, level, pts, tau, True)
    st = project(level, pts)
    enemy = project(level, base_alloc(arch, level))
    red = 100 / (100 + enemy["arm"])
    _, skills, _ = ARCH[arch]
    rk = ranks_at(level)
    cd0 = lambda a: max(0.3, v(AB[a]["cooldown"]) * 100 / (100 + st["haste"]))
    host = skills[0]
    host_dps = skill_dmg(host, st, rk[0]) * ASSUME["skill_hit"] / (cd0(host) + tau) * red
    cards = {
        "K13 拳头借给技能(宿主)": d0 + 0.6 * st["ad"] * ASSUME["skill_hit"] / (cd0(host) + tau) * red,
        "K09 攒够一顿狠的(宿主)": d0 - host_dps + host_dps * 1.8 * (cd0(host) + tau) / (1.5 * cd0(host) + tau),
        "K06 再来一遍(宿主)": d0 + 0.6 * host_dps,
        "A11 读书人打架": d0 + st["as"] * 0.4 * st["ap"] * ASSUME["basic_uptime"] * red,
    }
    # 每点平均边际（最优单点）
    best = max(power(arch, level, {**pts, s: pts.get(s, 0) + 1}, tau, True)[0] / p0 - 1 for s in STATS)
    return {k: round((d / d0 - 1) / best, 1) for k, d in cards.items()}, round(100 * best, 2)


def main():
    out = {"assume": ASSUME, "curves": {}, "keystone_eq": {}, "greedy": {}, "cards": {}}
    for arch in ARCH:
        for level in (6, 10, 16):
            for tau in (0.0, 4.0):
                key = f"{arch}_L{level}_tau{int(tau)}"
                out["curves"][key] = {s: marginal_curve(arch, level, tau, s) for s in STATS}
                out["keystone_eq"][key] = {s: keystone_point_equiv(arch, level, tau, s) for s in STATS}
                out["greedy"][key] = best_alloc_greedy(arch, level, tau, 3 * level)
                out.setdefault("greedy_noks", {})[key] = best_alloc_greedy(arch, level, tau, 3 * level, keystones=False, lookahead=1)
                out["cards"][key] = card_point_equiv(arch, level, tau)
    for key in out["curves"]:
        c = out["curves"][key]
        print(key, "marg% @0/9/18/30:", {s: (c[s][0], c[s][9], c[s][17], c[s][30]) for s in STATS})
        print("   keystone=bestpts(d%)", out["keystone_eq"][key], "greedy", out["greedy"][key], "noks", out["greedy_noks"][key],
              "cards=pts", list(out["cards"][key][0].values()), "bestpt%", out["cards"][key][1])
    (Path(__file__).with_name("a13_stats.json")).write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()

"""A13 冷却急速约束候选的离线模拟（L2，只读 content.json）。

问题：自动强化（M-12）下 Q/W/E 不耗劲，劲耗不再是急速的刹车；急速同时提高
(1) 技能释放次数，(2) 技能命中回劲 → 强化次数，(3) 宿主技能可用次数 → 强化次数。
本脚本比较“现行（技能耗劲）/ M-12 v1 无约束 / 各约束候选”下急速与冷却返还牌的收益。

节奏校准沿用 B01 auto_empower_sim：τ = 技能转好后等待出手的平均秒数（指数分布）；
τ=4 为原生 AI 校准，τ=1.5 为“熟练真人”假设，τ=0.3 为“一转好就放”上限。
用法：python -B a13_haste.py → a13_haste.json + 控制台表
"""
from __future__ import annotations

import json
import random
from pathlib import Path

ROOT = Path(__file__).resolve().parents[6]
CONTENT = json.loads((ROOT / "SourceData" / "Demo" / "content.json").read_text(encoding="utf-8"))
AB = {a["id"]: a for a in CONTENT["abilities"]}
DT, LEVEL, SECS, RUNS = 0.02, 10, 60.0, 20
KB5B_SEC_PER_MOMENTUM = 0.08
INCOME_MULT = 1.0  # 全部劲收入的倍率（敏感度：S6 L3 原生交战毛收入约为模型的 3–4 倍）
KB5B_MODE = "ratio"  # "ratio"（推荐口径）或 "flat"（0.08 s/劲，第一版）
UPTIME, HIT_P, TARGETS = 0.6, 0.75, 1.3  # 普攻在射程比例；技能命中率；平均命中目标数（上限 3）

BUILDS = {
    # 名, 技能, 宿主技能, 选项
    "skill": ("技能循环·攻宿主(板砖)+K01", ["active_zap", "active_calculus_drop", "active_hose_down"], "active_calculus_drop",
              {"k01": "active_zap"}),
    "element": ("元素循环·攻宿主(电)+脑力石+K25", ["active_seethe", "active_hose_down", "active_zap"], "active_zap",
                {"react": 0.5, "brains_ks": True, "k25": "active_zap"}),
    "fist": ("普攻·拳宿主+A02", ["active_elbow", "active_pants_down", "active_bail_out"], None, {"a02": True, "as_mult": 1.4}),
    "dash": ("冲刺·D02(+D01)", ["active_crotch_grab", "active_charged_ram", "active_bail_out"], "active_charged_ram",
             {"d02": True, "d01": True}),
    "extreme": ("叠满：元素+脑力石+K25+K01+K08×2(电)", ["active_seethe", "active_hose_down", "active_zap"], "active_zap",
                {"react": 0.5, "brains_ks": True, "k25": "active_zap", "k01": "active_hose_down", "k08": {"active_zap": 2}}),
    # S1 离群：A03 第 3 段算每个已学技能各一次技能命中，三技能各带 K01 → 每次第 3 段每个技能 −2 s（LDCombatCards.cpp A03 段）
    "a03k01": ("普攻引擎：A03+K01×3+A02，攻速×1.8，拳宿主", ["active_triple_combo", "active_elbow", "active_pants_down"], None,
               {"a02": True, "a03": True, "k01_all": True, "as_mult": 1.8}),
}

REGIMES = {
    # 劲架构（M-13，S5 的 A–E 命名）下的基线
    "old": "架构 C 能量（现行）：技能耗劲，无强化，被动 5/s",
    "C_y16": "架构 C + 回劲牌 Y16（每 10 急速每次技能命中 +1 劲）",
    "C_A50": "架构 C + H1 冷却下限 50%",
    "D_shared": "架构 D 共享：技能耗劲 + 强化 T60/C50，被动 5/s",
    "m12": "架构 B 怒气（-LDEmpower v1）：不耗劲，无急速约束",
    # 架构 B 下的急速约束候选
    "A_floor50": "B + H1 冷却下限 50%（急速+返还合计）",
    "A_floor65": "B + H1' 冷却下限 65%",
    "B_soft": "B + H2 急速收益递减：有效急速 = 100H/(100+H)",
    "C_emp_base": "B + H3 强化不吃急速",
    "D_income": "B + H4 技能命中回劲按实际/基础冷却折算",
    "LB": "B + S5 L-B（被动 0），无急速约束",
}


def v(x, d=0.0):
    return float(x.get("value", d)) if isinstance(x, dict) else (float(x) if x is not None else d)


def run(build, regime, H, tau, seed, cards=True, secs=SECS, stats_out=None):
    name, ids, host, opt = BUILDS[build]
    opt = dict(opt) if cards else {k: v for k, v in opt.items() if k in ("react", "brains_ks", "as_mult")}
    rng = random.Random(seed)
    old = regime in ("old", "C_y16", "C_A50", "D_shared", "C_kb5", "C_kb5b")
    ks5 = regime in ("C_kb5", "C_kb5b") and H >= 18  # 脑力关键石 KB-5 / KB-5b（模型中急速 = 脑力点）
    low = 0.0
    Heff = 100 * H / (100 + H) if regime == "B_soft" else H
    sk = []
    for i in ids:
        k08 = opt.get("k08", {}).get(i, 0)
        base = v(AB[i]["cooldown"]) * max(0.0, 1 - 0.35 * k08)
        sk.append({"id": i, "base": base, "orig": v(AB[i]["cooldown"]), "cost": v(AB[i]["momentum_cost"]) * (1 + 0.5 * k08), "ready": 0.0, "opp": None, "cast_at": -99.0,
                   "cd_this": base, "refunded": 0.0, "emp_cycle": False})
    m, t = 50.0, 0.0
    AS = 0.85 * (1 + 0.02 * (LEVEL - 1)) * opt.get("as_mult", 1.0)
    nb, dash_ready, dash_opp = 0.0, 0.0, None
    casts = emp = nhit = 0

    def gain(x):
        nonlocal m
        m = min(100.0, m + x * INCOME_MULT)

    def cd_of(s, empowered):
        if regime == "C_emp_base" and empowered:
            return s["base"]
        cd = max(0.3, s["base"] * 100 / (100 + Heff))
        if regime in ("A_floor50", "A_floor65", "C_A50"):
            cd = max(cd, (0.65 if regime == "A_floor65" else 0.5) * s["orig"])
        return cd

    def refund(s, sec):
        """剩余冷却缩减：受 A/E/C 约束。"""
        if t >= s["ready"]:
            return
        if regime == "C_emp_base" and s["emp_cycle"]:
            return
        if regime == "E_refund40":
            sec = min(sec, max(0.0, 0.4 * s["base"] - s["refunded"]))
        new = max(t, s["ready"] - sec)
        if regime in ("A_floor50", "C_A50"):
            new = max(new, s["cast_at"] + 0.5 * s["orig"])
        if regime == "A_floor65":
            new = max(new, s["cast_at"] + 0.65 * s["orig"])
        s["refunded"] += s["ready"] - new
        s["ready"] = min(s["ready"], new)

    lc = False

    def try_emp(fist=False):
        nonlocal m, emp
        T, C = ((90, 90) if fist else (70, 70)) if lc else (60, 50)
        if (not old or regime == "D_shared") and m >= T:
            m -= C
            emp += 1
            return True
        return False

    while t < secs:
        low += DT if m < 25 else 0.0
        # 脑力属性交战回劲 0.06/点（模型中急速全部来自脑力点）；KB-5 负劲时没有交战被动回劲
        if not (regime == "C_kb5" and m < 0):
            gain(((5.0 if old else 0.0 if regime == "LB" else 2.5) + 0.06 * H) * DT)
        for s in sk:
            if t < s["ready"]:
                continue
            if s["opp"] is None:
                s["opp"] = t + rng.expovariate(1 / tau)
            if t < s["opp"]:
                continue
            extra_cd = 0.0
            if old and m < s["cost"] and not ks5:
                continue  # 等劲
            if old and ks5 and regime == "C_kb5" and m - s["cost"] < -30:
                continue
            if old:
                if regime == "C_kb5b" and ks5 and m < s["cost"]:
                    miss = s["cost"] - max(m, 0.0)
                    if KB5B_MODE == "ratio":  # 缺几成劲，就多等几成未加速的定义冷却（不吃 K08 与急速）
                        extra_cd = miss / s["cost"] * s["orig"]
                    else:
                        extra_cd = KB5B_SEC_PER_MOMENTUM * miss
                    m = 0.0
                else:
                    m -= s["cost"]
            e = host is not None and s["id"] == host and try_emp()
            casts += 1
            s["cast_at"], s["refunded"], s["emp_cycle"] = t, 0.0, e
            s["ready"], s["opp"] = t + cd_of(s, e) + extra_cd, None
            hit = rng.random() < HIT_P
            if hit and not e:
                inc = 5.0 * min(3.0, TARGETS)
                if regime == "D_income":
                    inc *= cd_of(s, False) / s["base"]
                if regime == "C_y16":
                    inc += int(H // 10) * min(3.0, TARGETS)
                gain(inc)
            if hit and opt.get("k01") == s["id"]:
                for o in sk:
                    if o is not s:
                        refund(o, 1.0)
            if hit and opt.get("k01_all"):
                for o in sk:
                    if o is not s:
                        refund(o, 1.0)
            if hit and opt.get("react") and rng.random() < opt["react"]:
                if not e:
                    gain(10.0)
                    if old and opt.get("brains_ks"):
                        gain(0.3 * s["cost"])
                if opt.get("brains_ks"):
                    for o in sk:
                        refund(o, 1.0)
                if opt.get("k25") == s["id"]:
                    refund(s, 3.0)
            break
        # D 冲刺：交战中转好后平均 3s 用掉；D01 接触参赛者刷新（按 50% 接触率）
        if dash_opp is None and t >= dash_ready:
            dash_opp = t + rng.expovariate(1 / 3.0)
        if dash_opp is not None and t >= dash_opp:
            contact = rng.random() < 0.5
            dash_ready = t + (0.0 if (contact and opt.get("d01")) else 9.0)
            dash_opp = None
            if contact and opt.get("d02"):
                for o in sk:
                    refund(o, 1.5)
        if t >= nb:
            nb = t + 1 / AS
            if rng.random() < UPTIME:
                e = False
                nhit += 1
                if host is None:
                    # 实现为一次扣费强化 1 拳（B02-S5 MOMENTUM.md §0 第 1 条）
                    e = try_emp(fist=True)
                if not e:
                    gain(10 / AS / 1.334)
                if opt.get("a03") and nhit % 3 == 0:
                    if not e:
                        gain(5.0)
                    if opt.get("k01_all"):
                        for s in sk:
                            for o in sk:
                                if o is not s:
                                    refund(o, 1.0)
                if opt.get("a02"):
                    pend = [o for o in sk if t < o["ready"]]
                    if pend:
                        refund(rng.choice(pend), 0.5)
        t += DT
    if stats_out is not None:
        stats_out["low_frac"] = low / secs
    return casts, emp


def stats(build, regime, H, tau, cards=True):
    rows = [run(build, regime, H, tau, 1000 + i, cards) for i in range(RUNS)]
    c = sum(r[0] for r in rows) / RUNS
    e = sum(r[1] for r in rows) / RUNS
    return round(c, 2), round(e, 2)


def main():
    out = {"builds": {k: v[0] for k, v in BUILDS.items()}, "regimes": REGIMES, "grid": {}, "cards": {}}
    for build in BUILDS:
        for tau in (0.3, 1.5, 4.0):
            for regime in REGIMES:
                row = {}
                for H in (0, 18, 36, 54, 81):
                    row[H] = stats(build, regime, H, tau)
                out["grid"][f"{build}|tau{tau}|{regime}"] = row
                c0, e0 = row[0]
                c81, e81 = row[81]
                # 输出指数：每次释放 1 + 强化价值 V（V=1：一次强化≈多一次释放）
                o0, o81 = c0 + e0, c81 + e81
                print(f"{build:7s} tau{tau:<3} {regime:11s} casts/min {c0:6.1f}->{c81:6.1f} ({100*(c81/c0-1):+5.0f}%)"
                      f"  emp/min {e0:5.1f}->{e81:5.1f}  output(V=1) {100*(o81/o0-1):+5.0f}%")
            # 牌价值（急速 18，脑力关键石门槛）：有牌 vs 无牌
            for regime in REGIMES:
                cw = stats(build, regime, 18, tau, True)
                cn = stats(build, regime, 18, tau, False)
                out["cards"][f"{build}|tau{tau}|{regime}"] = {"with": cw, "without": cn,
                                                               "output_gain_pct": round(100 * ((cw[0] + cw[1]) / max(1e-9, cn[0] + cn[1]) - 1), 1)}
    Path(__file__).with_name("a13_haste.json").write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding="utf-8")
    for k, x in out["cards"].items():
        print("card", k, x)


if __name__ == "__main__":
    main()

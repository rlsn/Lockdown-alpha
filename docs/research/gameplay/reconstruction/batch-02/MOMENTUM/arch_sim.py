"""劲资源架构比较（L2，B02-S5，M-13）。只读 SourceData/Demo/content.json。

同一组构筑在六种资源规则下各跑一遍：
  A 纯冷却；B 怒气（技能不耗劲，劲只付宿主强化，= -LDEmpower v1）；C 能量（技能耗劲，无通用强化，= 现行默认）；
  D 共享（技能耗劲 + 劲 >= T 时宿主动作强化并另付 S）；E 高劲（技能耗劲，劲 >= T 时宿主动作强化；普攻/D 宿主强化另付少量）；
  E2 高劲·全技能（原创：技能耗劲，劲 >= T 时任何 Q/W/E 都是强化版，不另付，没有宿主）；
  F 透支（C + 劲最低可降到 −30，劲为负时没有交战被动；= S3 脑力关键石 KB-5 作为全员规则）；
  G 满溢（原创：C + 劲满后继续获得的部分存进“满溢”，最多 40；满溢存满时宿主下一次动作强化并清空；技能永远花不到满溢）。

模型（全部是假设，L2）：
- 单人视角 L10，持续交战，劲从 50 开始。技能转好后按指数分布 τ 等出手机会；普攻按攻击间隔、在射程内比例 UPTIME。
- 急速全部来自脑力点，每点另给 0.06/s 劲回复（S3 口径）。
- 收入沿用现行：交战被动 5/s（B 为 2.5）、普攻约 7.5/s × 在手、技能命中 5、反应 10（单目标模型，反应劲 <= 本次耗劲，满足 S4 上限）。
- 价值代理：技能一次 = 现行劲耗（设计者给的价格 ≈ 强度）；强化一次另加 EMP_BONUS × 该动作价值（拳宿主按 25）。
  强化动作自身不产劲（E1）。
- 出手机会有好坏（差 0.5 / 一般 1 / 好 2，概率 .3/.5/.2），价值乘这个系数。贪心策略：转好、有出手机会、付得起就放。
  理性策略：遇到差机会时，若花掉会挤掉更好的用途（耗劲架构：付完付不起其他敌对技能，或掉出高劲门槛）就放过、重新等机会；
  纯冷却下只在冷却 <= 3 s 时放过。
  决策价值 = 理性产出 / 贪心产出 − 1；资源带来的决策价值 = 该架构的决策价值 − A 的决策价值。

用法：python -B arch_sim.py → arch_sim.json + 控制台表
"""
from __future__ import annotations

import json
import math
import random
from pathlib import Path

CONTENT = Path(__file__).resolve().parents[6] / "SourceData" / "Demo" / "content.json"
DT = 0.02
LEVEL = 10
UPTIME = 0.8
HIT_P = 0.75
EMP_BONUS = 0.5
FIST_VALUE = 25.0
SELF_ONLY = {"active_not_mad", "active_unplug", "active_brace", "active_triple_combo", "active_flurry_rush", "active_bail_out"}

# 名, 技能, 急速, 攻速倍率, 宿主（技能 id / basic / dash）, 额外
BUILDS = {
    "bare": ("裸构筑", ["active_elbow", "active_snark_bolt", "active_not_mad"], 0, 1.0, "active_snark_bolt", {}),
    "fist": ("普攻攻速", ["active_triple_combo", "active_bail_out", "active_not_mad"], 0, 1.8, "basic", {"third_breath": 10}),
    "heavy": ("慢速重击", ["active_calculus_drop", "active_charged_ram", "active_elbow"], 0, 0.85, "basic", {}),
    "haste": ("急速技能（无回劲投资）", ["active_zap", "active_calculus_drop", "active_hose_down"], 100, 1.0, "active_calculus_drop", {}),
    "engine": ("永动机（急速 + 回劲投资）", ["active_zap", "active_calculus_drop", "active_hose_down"], 100, 1.0, "active_calculus_drop",
               {"pay_back": {"active_zap": 6}, "quick_brain": True, "brains": True, "reaction": 0.3}),
    "element": ("元素反应", ["active_seethe", "active_hose_down", "active_zap"], 40, 1.0, "active_zap",
                {"reaction": 0.5, "reaction_card": 15, "brains": True}),
    "shield": ("护盾防反", ["active_not_mad", "active_unplug", "active_brace"], 0, 1.0, "active_not_mad", {"thick_skin": True}),
    "dash": ("冲刺机动", ["active_bail_out", "active_crotch_grab", "active_charged_ram"], 0, 1.2, "dash", {}),
    "zone": ("工事区域", ["active_school_bag", "active_desk_fan", "active_quick_meeting"], 20, 1.0, "active_school_bag", {}),
}

ARCHS = {
    "A": {"cost": False, "emp": None},
    "B": {"cost": False, "emp": "B", "T": 60, "C": 50, "passive": 2.5},
    "C": {"cost": True, "emp": None},
    "D": {"cost": True, "emp": "D", "T": 80, "S": 20},
    "E": {"cost": True, "emp": "E", "T": 70, "e_host_cost": 15},
    "E2": {"cost": True, "emp": "E2", "T": 70},
    "G": {"cost": True, "emp": "G", "bank": 40.0},
    "F": {"cost": True, "emp": None, "overdraft": True},
}
# 出手机会的好坏：差（目标在边缘、只能蹭到）/ 一般 / 好（目标受控、残血、扎堆）。价值乘这个系数。
QUALITY = ((0.5, 0.3), (1.0, 0.5), (2.0, 0.2))


def draw_q(rng):
    r = rng.random()
    for q, p in QUALITY:
        if r < p:
            return q
        r -= p
    return QUALITY[-1][0]


def v(x, d=0.0):
    return float(x.get("value", d)) if isinstance(x, dict) else (float(x) if x is not None else d)


def fight(content, build, arch, seconds, rng, tau=4.0, smart=False, haste=None, start=50.0, hooks=None):
    name, ids, H, asm, host, ex = BUILDS[build]
    if haste is not None:
        H = haste
    P = {**ARCHS[arch], **(hooks or {})}
    ab = {a["id"]: a for a in content["abilities"]}
    sk = []
    for i in ids:
        base_cost = v(ab[i]["momentum_cost"])
        sk.append({"id": i, "cd": max(0.3, v(ab[i]["cooldown"]) * 100 / (100 + H)), "value": base_cost,
                   "cost": base_cost * P.get("cost_scale", 1.0) if P["cost"] else 0.0,
                   "hostile": i not in SELF_ONLY, "ready": 0.0, "opp": None})
    itv = 1 / (0.85 * (1 + 0.02 * (LEVEL - 1)) * asm)
    T = P.get("T", 999)
    m, t, nb, dash_ready, dash_opp, thick, n_basic = start, 0.0, 0.0, 0.0, None, 0.0, 0
    st = dict(out=0.0, casts=0, emp=0, starve=0.0, dry=0.0, full=0.0, armed=0.0, wasted=0.0, held=0.0, burnout=0.0, out5=0.0, low25=0.0,
              dry_runs=[])
    mx = P.get("max", 100.0)
    bank = 0.0
    dry_run = 0.0

    def gain(x, empowered=False):
        nonlocal m, bank
        x *= P.get("k", 1.0)
        if x <= 0 or empowered:
            return
        if m + x > mx:
            over = m + x - mx
            if P["emp"] == "G":
                put = min(over, P["bank"] - bank)
                bank += put
                over -= put
            st["wasted"] += over
        m = min(mx, m + x)

    def score(x):
        st["out"] += x
        if t < 4.8:
            st["out5"] += x

    def emp_check(action_cost, is_host, zero_cost_host=False):
        """返回 (是否强化, 本次总付费)。G 的强化只花满溢，不花劲。"""
        e = P["emp"]
        if e == "G":
            return (True, action_cost) if is_host and bank >= P["bank"] else (False, action_cost)
        if e is None or m < T:
            return False, action_cost
        if e == "E2":
            return (False, action_cost) if zero_cost_host else (True, action_cost)
        if not is_host:
            return False, action_cost
        if e == "B":
            return True, action_cost + P["C"]
        if e == "D":
            return (True, action_cost + P["S"]) if m >= action_cost + P["S"] else (False, action_cost)
        if e == "E":
            extra = P.get("e_host_cost", 0.0) if zero_cost_host else 0.0
            return (True, action_cost + extra) if m >= action_cost + extra else (False, action_cost)
        return False, action_cost

    while t < seconds:
        # 交战被动；急速全部来自脑力点（S3 口径），每点同时给 0.06/s 劲回复。透支（劲为负）时没有被动。
        if not (P.get("overdraft") and m < 0):
            gain((P.get("passive", 5.0) + 0.06 * H) * DT)
        if ex.get("thick_skin") and t >= thick:
            gain(10.0)
            thick = t + 5.0
        burnout = False
        if P.get("overdraft") and m < 0:
            st["burnout"] += DT
        wanted = blocked = 0
        cast_done = False
        for s in sk:
            if t < s["ready"]:
                continue
            if s["opp"] is None:
                s["opp"] = t + (rng.expovariate(1 / tau) if tau > 0 else 0.0)
                s["q"] = draw_q(rng)
            if t < s["opp"]:
                continue
            wanted += 1
            if cast_done:
                continue
            is_host = s["id"] == host
            emp, pay = emp_check(s["cost"], is_host)
            can = m >= pay or (P.get("overdraft") and m - pay >= -P.get("floor", 30.0))
            if not can:
                blocked += 1
                continue
            if smart and s["q"] < 1.0:
                # 差机会：资源架构里，花掉会挤掉更好的用途时先放过（重新等一次出手机会）；纯冷却里只在冷却短时放过
                if not P["cost"]:
                    skip = s["cd"] <= 3.0
                elif P["emp"] in ("D", "E", "E2"):
                    skip = m - pay < T + (P.get("S", 0.0) if P["emp"] == "D" else 0.0) or m - pay < max(
                        (o["cost"] for o in sk if o is not s and o["hostile"]), default=0.0)
                else:
                    skip = m - pay < max((o["cost"] for o in sk if o is not s and o["hostile"]), default=0.0)
                if skip:
                    st["held"] += 1
                    s["opp"] = None
                    continue
            m -= pay
            s["ready"], s["opp"] = t + s["cd"], None
            st["casts"] += 1
            score(s["value"] * s["q"] * (1 + (EMP_BONUS if emp else 0.0)))
            if emp:
                st["emp"] += 1
                bank = 0.0
            if s["hostile"] and rng.random() < HIT_P:
                gain(P.get("k_cast", 1.0) * (5.0 + ex.get("pay_back", {}).get(s["id"], 0.0) + (H / 10 if ex.get("quick_brain") else 0.0)), emp)
                if ex.get("reaction") and rng.random() < ex["reaction"]:
                    gain(P.get("k_cast", 1.0) * (min(10.0 + ex.get("reaction_card", 0.0), max(s["cost"], 10.0)) if P["cost"] else 10.0 + ex.get("reaction_card", 0.0)), emp)
            cast_done = True
        if wanted and blocked:
            st["starve"] += DT
        if wanted and blocked == wanted:
            st["dry"] += DT
            dry_run += DT
        elif dry_run > 0:
            st["dry_runs"].append(dry_run)
            dry_run = 0.0
        if dash_opp is None and t >= dash_ready:
            dash_opp = t + rng.expovariate(1 / 3.0)
        if dash_opp is not None and t >= dash_opp:
            dash_ready, dash_opp = t + 9.0, None
            if host == "dash":
                emp, pay = emp_check(0.0, True, zero_cost_host=True)
                if emp and m >= pay:
                    m -= pay
                    st["emp"] += 1
                    bank = 0.0
                    score(FIST_VALUE * 1.2 * EMP_BONUS)
        if t >= nb:
            nb = t + itv
            if rng.random() < UPTIME:
                n_basic += 1
                emp = False
                if host == "basic":
                    emp, pay = emp_check(0.0, True, zero_cost_host=True)
                    if emp and m >= pay:
                        m -= pay
                        st["emp"] += 1
                        bank = 0.0
                        score(FIST_VALUE * EMP_BONUS)
                    else:
                        emp = False
                gain(10 * itv / 1.334, emp)
                if ex.get("third_breath") and n_basic % 3 == 0:
                    gain(ex["third_breath"], emp)
        if m < 25:
            st["low25"] += DT
        if m >= mx:
            st["full"] += DT
        if P["emp"] and m >= T:
            st["armed"] += DT
        t += DT
    if dry_run > 0:
        st["dry_runs"].append(dry_run)
    return st


def run(content, build, arch, tau, smart, n=40, secs=30.0, **kw):
    rows = [fight(content, build, arch, secs, random.Random(700 + i), tau=tau, smart=smart, **kw) for i in range(n)]
    k = 60 / secs / n
    runs = sorted(x for r in rows for x in r["dry_runs"])
    return {
        "dry_run_mean_s": round(sum(runs) / len(runs), 2) if runs else 0.0,
        "dry_run_p90_s": round(runs[int(0.9 * (len(runs) - 1))], 2) if runs else 0.0,
        "out_pm": round(sum(r["out"] for r in rows) * k, 1),
        "out_first5": round(sum(r["out5"] for r in rows) / n, 1),
        "casts_pm": round(sum(r["casts"] for r in rows) * k, 1),
        "emp_pm": round(sum(r["emp"] for r in rows) * k, 1),
        "starve_pct": round(100 * sum(r["starve"] for r in rows) / n / secs, 1),
        "dry_pct": round(100 * sum(r["dry"] for r in rows) / n / secs, 1),
        "full_pct": round(100 * sum(r["full"] for r in rows) / n / secs, 1),
        "armed_pct": round(100 * sum(r["armed"] for r in rows) / n / secs, 1),
        "wasted_ps": round(sum(r["wasted"] for r in rows) / n / secs, 2),
        "burnout_pct": round(100 * sum(r["burnout"] for r in rows) / n / secs, 1),
        "low25_pct": round(100 * sum(r["low25"] for r in rows) / n / secs, 1),
    }


def main():
    content = json.loads(CONTENT.read_text(encoding="utf-8"))
    res = {"main": {}, "haste": {}, "grid": {}}
    keys = ("out_pm", "emp_pm", "dry_pct", "dry_run_p90_s", "full_pct", "armed_pct", "burnout_pct")
    for tau in (4.0, 0.3):
        for arch in ARCHS:
            for b in BUILDS:
                g = run(content, b, arch, tau, False)
                s = run(content, b, arch, tau, True)
                g["smart_out_pm"] = s["out_pm"]
                g["decision_pct"] = round(100 * (s["out_pm"] / g["out_pm"] - 1), 1) if g["out_pm"] else 0.0
                res["main"][f"tau{tau}_{arch}_{b}"] = g
        print(f"== τ{tau}（列：{' / '.join(keys)} / 决策价值%）")
        for b in BUILDS:
            print(f"  {BUILDS[b][0]}")
            for arch in ARCHS:
                g = res["main"][f"tau{tau}_{arch}_{b}"]
                print(f"    {arch:<3}", " ".join(f"{g[k]:>7}" for k in keys), f"{g['decision_pct']:>6}")
    for arch in ARCHS:
        for b in ("haste", "engine", "element", "bare"):
            res["haste"][f"{arch}_{b}"] = {str(H): run(content, b, arch, 0.3, False, n=20, haste=H)["out_pm"] for H in (0, 40, 80, 120)}
    print("== 急速 0/40/80/120（τ0.3，产出/分）")
    for k, row in res["haste"].items():
        print(f"  {k:<14}", row)
    for tau in (4.0, 0.3):
        for T in (50, 60, 70, 80, 90):
            res["grid"][f"tau{tau}_E2_T{T}"] = {b: run(content, b, "E2", tau, False, n=20, hooks={"T": T}) for b in BUILDS}
            res["grid"][f"tau{tau}_E_T{T}"] = {b: run(content, b, "E", tau, False, n=20, hooks={"T": T}) for b in BUILDS}
            for S in (10, 20, 30):
                res["grid"][f"tau{tau}_D_T{T}_S{S}"] = {b: run(content, b, "D", tau, False, n=20, hooks={"T": T, "S": S})
                                                        for b in BUILDS}
    print("== 网格：每分钟强化次数（最少 – 最多构筑）/ 就绪%")
    for k, row in res["grid"].items():
        e = [row[b]["emp_pm"] for b in BUILDS]
        a = [row[b]["armed_pct"] for b in BUILDS]
        print(f"  {k:<18} 强化 {min(e):>5} – {max(e):>5}  就绪 {min(a):>5} – {max(a):>5}")
    Path(__file__).with_name("arch_sim.json").write_text(json.dumps(res, ensure_ascii=False, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()

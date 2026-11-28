"""B02-S5 劲循环 L2 复核：把 B01 v1 模型（auto_empower_sim.py）对齐到已实现的规则，并比较劲循环候选。

与 v1 的差别（都是已实现规则，见 docs/systems/COMBAT_AND_GROWTH.md「自动强化实验」）：
- 拳宿主一次扣费只强化 1 拳（v1 模型是 3 拳）；
- 强化拳本身不回劲（E1），之后的普通拳照常回劲；
- 进场劲可设为 50 或原生观察到的高位（触发前劲均值 75.5）；
- 普攻在射程内的比例 UPTIME 可调（原生 AI 贴身连打，高于 v1 的 0.6）。

用法：python -B recal_sim.py → recal_sim.json + 控制台表
"""
from __future__ import annotations

import json
import math
import random
import sys
from pathlib import Path

V1 = Path(__file__).resolve().parents[2] / "batch-01" / "momentum-r" / "momentum"
sys.path.insert(0, str(V1))
import auto_empower_sim as ae  # noqa: E402

DT = ae.DT
HIT_P = ae.HIT_P
SELF_ONLY = ae.SELF_ONLY
BUILDS = ae.BUILDS


def fight(content, build, K, start, seconds, rng):
    """K: T, C（可按宿主 C_basic/C_skill/C_dash 覆盖）, passive, fist_n, uptime, tau, basic_scale, skill_targets_gain."""
    _, ids, H, asm, host, host_id, ex = BUILDS[build]
    ab = {a["id"]: a for a in content["abilities"]}
    sk = [{"id": i, "cd": max(0.3, ae.v(ab[i]["cooldown"]) * 100 / (100 + H)), "ready": 0.0, "opp": None,
           "hostile": i not in SELF_ONLY} for i in ids]
    AS = 0.85 * (1 + 0.02 * (ae.LEVEL - 1)) * asm
    itv = 1 / AS
    T = K["T"]
    C = K.get({"basic": "C_basic", "skill": "C_skill", "dash": "C_dash"}[host], K["C"])
    m, t, nb, dash_ready, dash_opp, thick = start, 0.0, 0.0, 0.0, None, 0.0
    fist_left = 0
    st = dict(emp=0, first=None, host_actions=0, wasted=0.0, area=0.0, income=0.0, armed=0.0)

    def gain(x):
        nonlocal m
        if x <= 0:
            return
        st["income"] += x
        room = 100 - m
        if x > room:
            st["wasted"] += x - room
        m = min(100.0, m + x)

    def try_empower():
        nonlocal m
        if m >= T:
            m -= C
            st["emp"] += 1
            if st["first"] is None:
                st["first"] = t
            return True
        return False

    tau = K.get("tau", 4.0)
    while t < seconds:
        gain(K.get("passive", 2.5) * DT)
        if ex.get("thick_skin") and t >= thick:
            gain(10.0)
            thick = t + 5.0
        for s in sk:
            if t < s["ready"]:
                continue
            if s["opp"] is None:
                s["opp"] = t + (rng.expovariate(1 / tau) if tau > 0 else 0.0)
            if t < s["opp"]:
                continue
            s["ready"], s["opp"] = t + s["cd"], None
            emp = False
            if host == "skill" and s["id"] == host_id:
                st["host_actions"] += 1
                emp = try_empower()
            if s["hostile"] and rng.random() < HIT_P and not emp:
                gain(5.0 * K.get("skill_targets_gain", 1.0))
                if ex.get("reaction") and rng.random() < ex["reaction"]:
                    gain(10.0 + ex.get("reaction_card", 0.0))
            break
        if dash_opp is None and t >= dash_ready:
            dash_opp = t + rng.expovariate(1 / ae.TAU_DASH)
        if dash_opp is not None and t >= dash_opp:
            dash_ready, dash_opp = t + 9.0, None
            if host == "dash":
                st["host_actions"] += 1
                try_empower()
        if t >= nb:
            nb = t + itv
            if rng.random() < K.get("uptime", 0.6):
                emp = False
                if host == "basic":
                    st["host_actions"] += 1
                    if fist_left > 0:
                        fist_left -= 1
                        emp = True
                    elif try_empower():
                        fist_left = K.get("fist_n", 1) - 1
                        emp = True
                if not emp:
                    gain(10 * itv / 1.334 * K.get("basic_scale", 1.0))
                    if ex.get("third_breath") and rng.random() < 1 / 3:
                        gain(ex["third_breath"])
        st["area"] += m * DT
        if m >= T:
            st["armed"] += DT
        t += DT
    return st


def evaluate(content, K, start, n_short=200, n_long=30, secs=30.0):
    out = {}
    mu, sg = math.log(4.8), math.sqrt(2 * math.log(5.4 / 4.8))
    for b in BUILDS:
        rng = random.Random(3)
        got, emps, firsts = 0, 0, []
        for i in range(n_short):
            d = rng.lognormvariate(mu, sg)
            st = fight(content, b, K, start, d, random.Random(33 + i))
            emps += st["emp"]
            if st["first"] is not None:
                got += 1
                firsts.append(st["first"])
        firsts.sort()
        rows = [fight(content, b, K, start, secs, random.Random(500 + i)) for i in range(n_long)]
        e = sum(r["emp"] for r in rows) / n_long
        out[b] = {
            "emp_per_fight": round(emps / n_short, 2),
            "pct_fights_with_emp": round(100 * got / n_short, 1),
            "first_median": round(firsts[len(firsts) // 2], 2) if firsts else None,
            "interval_s": round(secs / e, 2) if e else None,
            "mean_m": round(sum(r["area"] for r in rows) / n_long / secs, 1),
            "wasted_per_s": round(sum(r["wasted"] for r in rows) / n_long / secs, 2),
            "armed_pct": round(100 * sum(r["armed"] for r in rows) / n_long / secs, 1),
        }
    return out


V1_PARAMS = {"T": 60, "C": 50, "passive": 2.5}
SCENARIOS = {
    # 复核：v1 模型 → 已实现规则 → 原生 AI 行为
    "R0_v1_model(3拳,进场50,uptime0.6)": ({**V1_PARAMS, "fist_n": 3, "uptime": 0.6}, 50),
    "R1_单拳": ({**V1_PARAMS, "fist_n": 1, "uptime": 0.6}, 50),
    "R2_单拳+uptime0.9": ({**V1_PARAMS, "fist_n": 1, "uptime": 0.9}, 50),
    "R3_单拳+uptime0.9+进场75": ({**V1_PARAMS, "fist_n": 1, "uptime": 0.9}, 75),
    "R4_R3+AI饱和施法": ({**V1_PARAMS, "fist_n": 1, "uptime": 0.9, "tau": 0.0}, 75),
    # 候选（在 R3 行为下比较；参数都是 EMPOWER.* 级别的实验值）
    "M1_统一提价_T80C70": ({"T": 80, "C": 70, "passive": 2.5, "fist_n": 1, "uptime": 0.9}, 75),
    "M2_按宿主定价_拳T90C90": ({"T": 60, "C": 50, "C_basic": 90, "T_basic": 90, "passive": 2.5, "fist_n": 1, "uptime": 0.9}, 75),
    "M3_强化拳=3拳连段_C50": ({**V1_PARAMS, "fist_n": 3, "uptime": 0.9}, 75),
    "M4_普攻回劲减半": ({**V1_PARAMS, "fist_n": 1, "uptime": 0.9, "basic_scale": 0.5}, 75),
    "M5_被动0+普攻减半": ({**V1_PARAMS, "passive": 0.0, "fist_n": 1, "uptime": 0.9, "basic_scale": 0.5}, 75),
    "M6_进场回落到30(其余v1)": ({**V1_PARAMS, "fist_n": 1, "uptime": 0.9}, 30),
    "M7_清空式_T100C100": ({"T": 100, "C": 100, "passive": 2.5, "fist_n": 1, "uptime": 0.9}, 75),
    "M8_按宿主定价_拳T90C90_其余T70C70": ({"T": 70, "C": 70, "C_basic": 90, "T_basic": 90, "passive": 2.5, "fist_n": 1, "uptime": 0.9}, 75),
    "M9_M8+进场30": ({"T": 70, "C": 70, "C_basic": 90, "T_basic": 90, "passive": 2.5, "fist_n": 1, "uptime": 0.9}, 30),
}


def main():
    content = json.loads(ae.CONTENT.read_text(encoding="utf-8"))
    res = {}
    for name, (K, start) in SCENARIOS.items():
        if "T_basic" in K:
            # 按宿主门槛：门槛随宿主取值（拳宿主 T=C_basic，其余用 T）
            Kb = {**K}
            g = {}
            for b in BUILDS:
                kk = {**Kb, "T": Kb["T_basic"]} if BUILDS[b][4] == "basic" else Kb
                g[b] = evaluate(content, kk, start)[b]
        else:
            g = evaluate(content, K, start)
        res[name] = {"params": K, "start": start, "builds": g}
        print(name)
        for b in BUILDS:
            r = g[b]
            print(f"  {BUILDS[b][0]:<22} 间隔 {r['interval_s']!s:>6}s  首次 {r['first_median']!s:>5}s  "
                  f"有强化交战 {r['pct_fights_with_emp']:>5}%  每场 {r['emp_per_fight']:>4}  溢出 {r['wasted_per_s']}/s  就绪 {r['armed_pct']}%")
    Path(__file__).with_name("recal_sim.json").write_text(json.dumps(res, ensure_ascii=False, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()

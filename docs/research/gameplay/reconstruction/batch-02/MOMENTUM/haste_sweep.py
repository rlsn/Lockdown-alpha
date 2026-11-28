"""急速 × 劲循环（L2）：各技能宿主的强化次数/分随急速的变化，以及冷却下限 50%（等价急速封顶 100，本模型无返还）的影响。

复用 recal_sim.fight（R3 行为：1 拳/次、普攻在手 0.9、进场 75）。τ 为技能转好后到出手的平均延迟。
用法：python -B haste_sweep.py → haste_sweep.json + 控制台表
"""
from __future__ import annotations

import json
import random
from pathlib import Path

import recal_sim as rs

LOOPS = {
    "v1": {"T": 60, "C": 50, "passive": 2.5},
    "L-B": {"T": 60, "C": 50, "passive": 0.0, "basic_scale": 0.5},
    "L-C": {"T": 70, "C": 70, "passive": 2.5},
}
HOSTS = ["skill_atk", "element_atk", "shield_guard", "zone_ward", "bare_q"]
HASTES = [0, 40, 80, 120, 160]
TAUS = [0.3, 4.0]
SECS, N = 60.0, 30


def per_min(content, build, K, H, floor):
    name, ids, _, asm, host, host_id, ex = rs.BUILDS[build]
    eff = min(H, 100) if floor else H
    rs.BUILDS[build] = (name, ids, eff, asm, host, host_id, ex)
    try:
        rows = [rs.fight(content, build, K, 75.0, SECS, random.Random(900 + i)) for i in range(N)]
    finally:
        rs.BUILDS[build] = (name, ids, _, asm, host, host_id, ex)
    return round(sum(r["emp"] for r in rows) / N * 60 / SECS, 1)


def main():
    content = json.loads(rs.ae.CONTENT.read_text(encoding="utf-8"))
    res = {}
    for tau in TAUS:
        for loop, base in LOOPS.items():
            K = {**base, "fist_n": 1, "uptime": 0.9, "tau": tau}
            for floor in (False, True):
                key = f"tau{tau}_{loop}_{'floor50' if floor else 'nofloor'}"
                res[key] = {b: {str(H): per_min(content, b, K, H, floor) for H in HASTES} for b in HOSTS}
                print(key)
                for b in HOSTS:
                    print(f"  {b:<13}", "  ".join(f"H{H}:{res[key][b][str(H)]:>5}" for H in HASTES))
    Path(__file__).with_name("haste_sweep.json").write_text(json.dumps(res, ensure_ascii=False, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()

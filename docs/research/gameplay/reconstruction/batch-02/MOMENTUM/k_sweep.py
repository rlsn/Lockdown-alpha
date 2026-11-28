"""收入敏感度（L2，B02-S5）：劲在什么收入水平下还起作用，压哪些收入项。复用 arch_sim.run。

k：全部劲收入乘 k（与 B02-S3 A13 的口径一致）。k_cast：只乘“随施放次数增长”的收入（技能命中、反应、回劲牌）。
原生对照：B02-S6 L3 对决中毛收入是本模型基础的 3–4 倍，主要来自 K01 把施放推到冷却下限、脑力关键石返还、反应条款（附录 C）。
用法：python -B k_sweep.py → k_sweep.json + 控制台表
"""
from __future__ import annotations

import json
from pathlib import Path

import arch_sim as A

BUILDS = ("bare", "heavy", "haste", "engine", "element", "zone")
TAU = 0.3


def cell(content, b, arch, L, hooks):
    n = max(20, int(600 / L))
    g = A.run(content, b, arch, TAU, False, n=n, secs=L, hooks=hooks)
    s = A.run(content, b, arch, TAU, True, n=n, secs=L, hooks=hooks)
    a = A.run(content, b, "A", TAU, False, n=n, secs=L, hooks=hooks)
    return {"dry": g["dry_pct"], "low25": g["low25_pct"], "dec": round(100 * (s["out_pm"] / g["out_pm"] - 1), 1),
            "vs_A": round(g["out_pm"] / a["out_pm"], 2), "emp_fight": round(g["emp_pm"] * L / 60, 2)}


def show(title, rows):
    print(title)
    for b in BUILDS:
        r = rows[b]
        print(f"  {A.BUILDS[b][0]:<14} 卡劲 {r['dry']:>5}%  劲<25 {r['low25']:>5}%  决策 {r['dec']:>5}%  产出/纯冷却 {r['vs_A']:>4}  每场强化 {r['emp_fight']}")


def main():
    content = json.loads(A.CONTENT.read_text(encoding="utf-8"))
    res = {"k": {}, "compress": {}}
    for L in (4.0, 30.0):
        for k in (1.0, 1.5, 2.0, 3.0, 4.0):
            for arch in ("C", "E"):
                key = f"L{int(L)}_k{k}_{arch}"
                res["k"][key] = {b: cell(content, b, arch, L, {"k": k}) for b in BUILDS}
                show(f"== {key}", res["k"][key])
    # 原生近似：随施放增长的收入 ×4；再分别压不同的收入项
    variants = {
        "native_kcast4": {"k_cast": 4.0},
        "kcast4_passive0": {"k_cast": 4.0, "passive": 0.0},
        "kcast2": {"k_cast": 2.0},
        "kcast1(每次出手封顶)": {"k_cast": 1.0},
        "kcast1_passive2.5": {"k_cast": 1.0, "passive": 2.5},
    }
    for name, hooks in variants.items():
        for arch in ("C", "E"):
            key = f"L10_{name}_{arch}"
            res["compress"][key] = {b: cell(content, b, arch, 10.0, hooks) for b in BUILDS}
            show(f"== {key}", res["compress"][key])
    Path(__file__).with_name("k_sweep.json").write_text(json.dumps(res, ensure_ascii=False, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()

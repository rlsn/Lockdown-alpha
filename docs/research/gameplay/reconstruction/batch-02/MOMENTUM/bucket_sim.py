"""按交战长度分档的架构比较（L2，B02-S5）。复用 arch_sim.fight，按 B02-S6 原生节奏校准。

校准：S6 L3（REVIEW.md §7c）默认规则下技能循环样板 3.5–3.9 s 交战释放 7.5–8 次 → τ4 偏慢。
本脚本先报告每档 τ 下“急速技能”构筑在 C 里前 4 s 的施放次数，选出与原生最接近的 τ，再按交战长度
短爆发 4 s / 中 10 s / 长 30 s 比较各架构。劲从 50 开始（开局、复活、脱战回落值）。

用法：python -B bucket_sim.py → bucket_sim.json + 控制台表
"""
from __future__ import annotations

import json
import random
from pathlib import Path

import arch_sim as A

TAUS = (0.3, 1.0, 2.0, 4.0)
LENGTHS = (4.0, 10.0, 30.0)
ARCHS = ("A", "B", "C", "D", "E", "E2")


def casts_first4(content, build, arch, tau, n=60):
    rows = [A.fight(content, build, arch, 4.0, random.Random(300 + i), tau=tau) for i in range(n)]
    return round(sum(r["casts"] for r in rows) / n, 2)


def bucket(content, build, arch, tau, secs):
    n = max(20, int(900 / secs))
    g = A.run(content, build, arch, tau, False, n=n, secs=secs)
    s = A.run(content, build, arch, tau, True, n=n, secs=secs)
    g["decision_pct"] = round(100 * (s["out_pm"] / g["out_pm"] - 1), 1) if g["out_pm"] else 0.0
    g["out_per_fight"] = round(g["out_pm"] * secs / 60, 1)
    return g


def low25(content, build, tau, secs=4.0, n=60):
    return A.run(content, build, "C", tau, False, n=n, secs=secs)["low25_pct"]


def main():
    content = json.loads(A.CONTENT.read_text(encoding="utf-8"))
    res = {"calib": {}, "buckets": {}}
    print("== 校准（τ 标定未定）：C 规则 4 s 交战的施放次数 / 劲 <25 的时间%")
    print("   原生 S6 L3：技能循环 3.5–3.9 s 释放 7.5–8 次（可能含免费重放与分支额外释放）；劲 <25：技能循环 12.5%，元素与攻速 0%")
    for tau in TAUS:
        res["calib"][str(tau)] = {b: {"casts_4s": casts_first4(content, b, "C", tau), "low25_4s": low25(content, b, tau),
                                      "low25_10s": low25(content, b, tau, 10.0, 40)}
                                  for b in ("haste", "engine", "element", "fist", "bare")}
        print(f"  τ{tau}", {b: (v["casts_4s"], v["low25_4s"], v["low25_10s"]) for b, v in res["calib"][str(tau)].items()})
    for tau in (0.3, 1.0, 4.0):
        for L in LENGTHS:
            for arch in ARCHS:
                for b in A.BUILDS:
                    res["buckets"][f"tau{tau}_L{int(L)}_{arch}_{b}"] = bucket(content, b, arch, tau, L)
            print(f"== τ{tau} 交战 {int(L)} s（每场产出 / 卡劲% / 每场强化 / 决策价值%）")
            for b in A.BUILDS:
                cells = []
                for arch in ARCHS:
                    g = res["buckets"][f"tau{tau}_L{int(L)}_{arch}_{b}"]
                    cells.append(f"{arch}:{g['out_per_fight']:>6}/{g['dry_pct']:>4}/{round(g['emp_pm'] * L / 60, 2):>4}/{g['decision_pct']:>5}")
                print(f"  {A.BUILDS[b][0]:<14}", "  ".join(cells))
    Path(__file__).with_name("bucket_sim.json").write_text(json.dumps(res, ensure_ascii=False, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()

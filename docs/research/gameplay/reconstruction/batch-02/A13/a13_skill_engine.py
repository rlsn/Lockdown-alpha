"""A13：H1 冷却下限对 S6「技能永动机」样板的截断效果（L2）。

样板（LDBreakoutPresets.cpp breakout_skill_engine）：甩鞋 S06、电门 S10、板砖 S18；三个技能各一张 K01，板砖上 K06，Y16；脑力 18，急速 100（DEV）。
架构 C（技能耗劲）。分支对冷却与劲耗的补丁不建模（用定义冷却与劲耗）；甩鞋拾取返还按 S6 实测 0.67 s/交战秒近似为
“命中后 1 s 以概率 p 返还 55% 剩余冷却”。
节奏：付劲释放间隔中位 0.6 s（S6 L3）→ τ=0.3。交战长度：4 s（S6 L3 交战到击杀 3.2–4.3 s）与 30 s 持续。
Y16：按出手计（每次释放命中一次，急速/10 劲，即 S6 `-LDProtoY16PerRelease`）与按命中计（每次释放约 1.6 次原生命中）。
用法：python -B a13_skill_engine.py → a13_skill_engine.json
"""
from __future__ import annotations

import json
import random
from pathlib import Path

ROOT = Path(__file__).resolve().parents[6]
AB = {a["id"]: a for a in json.loads((ROOT / "SourceData" / "Demo" / "content.json").read_text(encoding="utf-8"))["abilities"]}
SKILLS = ["active_snark_bolt", "active_zap", "active_calculus_drop"]
DT, TAU, HIT_P, LEVEL = 0.02, 0.3, 0.75, 16
SLIPPER_P = 0.45


def v(x):
    return float(x["value"]) if isinstance(x, dict) else float(x)


def fight(secs, haste, floor, k01, y16_hits, seed, a03=False):
    rng = random.Random(seed)
    sk = [{"id": i, "base": v(AB[i]["cooldown"]), "cost": v(AB[i]["momentum_cost"]), "ready": 0.0, "opp": None, "cast": -99.0} for i in SKILLS]
    m, t, casts, free, nb, nhit = 50.0, 0.0, 0, 0, 0.0, 0
    pend = []  # (time, skill) 甩鞋拾取
    AS = 0.85 * (1 + 0.02 * (LEVEL - 1) + 0.02 * 18)

    def floor_at(s):
        return s["cast"] + floor * s["base"]

    def refund(s, sec):
        if t >= s["ready"]:
            return
        s["ready"] = max(t, s["ready"] - sec, floor_at(s))

    while t < secs:
        m = min(100.0, m + (5.0 + 0.06 * 18) * DT)
        for when, s in list(pend):
            if t >= when:
                pend.remove((when, s))
                refund(s, 0.55 * max(0.0, s["ready"] - t))
        for s in sk:
            if t < s["ready"]:
                continue
            if s["opp"] is None:
                s["opp"] = t + rng.expovariate(1 / TAU)
            if t < s["opp"] or m < s["cost"]:
                continue
            m -= s["cost"]
            casts += 1
            s["cast"] = t
            s["ready"] = t + max(0.3, s["base"] * 100 / (100 + haste), floor * s["base"])
            s["opp"] = None
            if rng.random() < HIT_P:
                m = min(100.0, m + 5.0 + (haste // 10) * (y16_hits if y16_hits else 1))
                if k01:
                    for o in sk:
                        if o is not s:
                            refund(o, 1.0)
                if s["id"] == "active_snark_bolt" and rng.random() < SLIPPER_P:
                    pend.append((t + 1.0, s))
            if s["id"] == "active_calculus_drop":
                free += 1  # K06 免费重放：不耗劲、不进冷却、不触发 K01
            break
        if t >= nb:
            nb = t + 1 / AS
            if rng.random() < 0.6:
                nhit += 1
                m = min(100.0, m + 10 / AS / 1.334)
                if a03 and nhit % 3 == 0 and k01:
                    for s in sk:
                        for o in sk:
                            if o is not s:
                                refund(o, 1.0)
        t += DT
    return casts, free


def mean(secs, **kw):
    n = 300 if secs <= 5 else 40
    r = [fight(secs, seed=7000 + i, **kw) for i in range(n)]
    return sum(a for a, _ in r) / n, sum(b for _, b in r) / n


def main():
    out = {}
    for secs in (4.0, 30.0):
        for y16 in (1, 1.6):
            for haste in (0, 100):
                for k01 in (False, True):
                    for floor in (0.0, 0.5, 0.65):
                        c, f = mean(secs, haste=haste, floor=floor, k01=k01, y16_hits=y16)
                        key = f"{int(secs)}s|y16x{y16}|H{haste}|K01{int(k01)}|floor{floor}"
                        out[key] = {"paid_casts": round(c, 2), "free_recasts": round(f, 2),
                                    "per_min": round(60 * (c + f) / secs, 1)}
                        print(key, out[key])
    Path(__file__).with_name("a13_skill_engine.json").write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()

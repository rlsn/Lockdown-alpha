"""A13 按交战长度分档：技能耗劲架构（C/D）下急速与冷却返还牌的价值，以及脑力关键石 KB-5 / KB-5b（L2）。

回应 B02-S6 REVIEW §7c：60 s 持续模型会低估短交战。每场交战从劲 50、技能全部就绪开始（与 B01 L4 的进场劲约 50 一致）。
节奏 τ：0.3 熟练真人；1.0 接近 S6 L3 观测（技能循环样板 3.5–3.9 s 交战释放 7.5–8 次，含免费重放）；4.0 为 B01/S5 的从容节奏。
用法：python -B a13_fight_length.py → a13_fight_length.json + 控制台表
"""
from __future__ import annotations

import json
from pathlib import Path

import a13_haste as H

LENGTHS = (4.0, 8.0, 15.0, 30.0, 60.0)
TAUS = (0.3, 1.0, 4.0)
REGIMES = {
    "old": "C 能量（现行）",
    "C_y16": "C + Y16",
    "D_shared": "D 共享（技能耗劲 + 强化 T60/C50）",
    "C_kb5": "C + 脑力石 KB-5 透支（−30，负劲无被动）",
    "C_kb5b": "C + 脑力石 KB-5b 以时抵劲（缺 1 劲 = 本技能 +0.08 s 冷却）",
    "m12": "B 怒气（参照）",
}
BUILDS = ("skill", "element", "fist", "dash", "extreme", "a03k01")


def runs_for(secs):
    return max(10, int(400 / secs))


def mean(build, regime, haste, tau, secs, cards=True):
    n = runs_for(secs)
    c = e = low = 0.0
    for i in range(n):
        st = {}
        a, b = H.run(build, regime, haste, tau, 2000 + i, cards, secs, st)
        c += a; e += b; low += st["low_frac"]
    return c / n, e / n, low / n


def main():
    out = {"lengths": LENGTHS, "taus": TAUS, "regimes": REGIMES, "rows": {}}
    for tau in TAUS:
        c, _, _ = mean("skill", "old", 0, tau, 3.7)
        print(f"calibration tau{tau}: skill build casts in 3.7 s (C, haste 0) = {c:.1f}")
        out.setdefault("calibration", {})[str(tau)] = round(c, 2)
    for build in BUILDS:
        for regime in REGIMES:
            for tau in TAUS:
                for secs in LENGTHS:
                    c0, e0, _ = mean(build, regime, 0, tau, secs)
                    c81, e81, _ = mean(build, regime, 81, tau, secs)
                    cw, ew, lw = mean(build, regime, 18, tau, secs, True)
                    cn, en, _ = mean(build, regime, 18, tau, secs, False)
                    row = {
                        "casts_h0": round(c0, 2), "casts_h81": round(c81, 2),
                        "haste_gain_pct": round(100 * ((c81 + e81) / max(1e-9, c0 + e0) - 1), 1),
                        "card_gain_pct": round(100 * ((cw + ew) / max(1e-9, cn + en) - 1), 1),
                        "low_frac_h18": round(lw, 3), "emp_h18": round(ew, 2),
                    }
                    out["rows"][f"{build}|{regime}|tau{tau}|{int(secs)}s"] = row
                print(build, regime, f"tau{tau}", " ".join(
                    f"{int(s)}s:h{out['rows'][f'{build}|{regime}|tau{tau}|{int(s)}s']['haste_gain_pct']:+.0f}"
                    f"/c{out['rows'][f'{build}|{regime}|tau{tau}|{int(s)}s']['card_gain_pct']:+.0f}"
                    f"/low{out['rows'][f'{build}|{regime}|tau{tau}|{int(s)}s']['low_frac_h18']:.2f}" for s in LENGTHS))
    Path(__file__).with_name("a13_fight_length.json").write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()

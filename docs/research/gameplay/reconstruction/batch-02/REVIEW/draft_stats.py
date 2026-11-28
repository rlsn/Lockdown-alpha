"""Draft, medal and camp-reward counts per AI contender per match from BotMatch Host logs (B02-S2 A12 request; read-only).

Usage: python -B draft_stats.py <Telemetry.log> ... [--out result.json]
Per contender and match (a match starts at each LD_MATCH_ROSTER slot=0; the idle Human host is left out):
LD_CARD_OFFER by source, LD_CARD RerollCards / SkipCards, the final level (LD_MATCH_SUMMARY_ROW), LD_MEDAL by cause,
LD_MEDAL_PREPARE by cause, the Boss medal offer and the medal then picked, and camp last hits (LD_CAMP_DEATH member lines with
a contender killer) by the monster's tier in SourceData/Demo/content.json.
"""
from __future__ import annotations

import argparse
import json
import re
import statistics as st
from collections import Counter, defaultdict
from pathlib import Path

KV = re.compile(r"(\w+)=(\"[^\"]*\"|\S+)")
ROOT = Path(__file__).resolve().parents[6]


def tiers() -> dict[str, str]:
    content = json.loads((ROOT / "SourceData" / "Demo" / "content.json").read_text(encoding="utf-8"))
    return {m["id"]: m["tier"] for m in content["camps"]["monsters"]}


def read(path: Path, tier_of: dict[str, str]):
    matches, cur, kinds = [], None, {}
    pending_boss = {}
    for line in path.open(encoding="utf-8", errors="replace"):
        i = line.find("LD_")
        if i < 0:
            continue
        tag, _, rest = line[i:].partition(" ")
        if tag not in ("LD_MATCH_ROSTER", "LD_CARD_OFFER", "LD_CARD", "LD_MEDAL", "LD_MEDAL_PREPARE", "LD_CAMP_DEATH",
                       "LD_MATCH_SUMMARY_ROW"):
            continue
        d = dict(KV.findall(rest))
        if tag == "LD_MATCH_ROSTER":
            if d.get("slot") == "0":
                cur = defaultdict(lambda: defaultdict(Counter))
                matches.append(cur)
                kinds = {}
            kinds[d.get("contender")] = d.get("kind")
            continue
        if cur is None:
            continue
        who = d.get("contender") or d.get("killer")
        if kinds.get(who) != "AI":
            continue
        row = cur[who]
        if tag == "LD_CARD_OFFER":
            row["offers"][d.get("source")] += 1
            if d.get("source") == "BossMedal":
                pending_boss[who] = d.get("cards")
        elif tag == "LD_CARD":
            if d.get("kind") in ("RerollCards", "SkipCards"):
                row["draft"][d["kind"]] += 1
            if d.get("kind") == "PickCard" and d.get("card") in (pending_boss.get(who) or "").split(","):
                pending_boss.pop(who)
                row["boss_medal"][d.get("card")] += 1
        elif tag == "LD_MEDAL":
            row["medal"][d.get("cause")] += 1
        elif tag == "LD_MEDAL_PREPARE":
            row["medal_prepare"][d.get("cause")] += 1
        elif tag == "LD_CAMP_DEATH" and "member" in d and d.get("killer"):
            row["camp_last_hits"][tier_of.get(d.get("monster"), "Boss")] += 1
        elif tag == "LD_MATCH_SUMMARY_ROW":
            row["final"]["level"] = int(d.get("level", 0))
    return [m for m in matches if m]


def summarise(rows: list[dict]) -> dict:
    out = {"contender_matches": len(rows)}
    for group in ("offers", "draft", "medal", "medal_prepare", "camp_last_hits"):
        keys = sorted({k for r in rows for k in r[group]})
        out[group] = {k: {"mean": round(st.mean(r[group][k] for r in rows), 2), "total": sum(r[group][k] for r in rows)}
                      for k in keys}
        out[group + "_total_mean"] = round(st.mean(sum(r[group].values()) for r in rows), 2)
    levels = [r["final"]["level"] for r in rows if r["final"]["level"]]
    out["final_level"] = {"mean": round(st.mean(levels), 2), "median": st.median(levels), "min": min(levels), "max": max(levels)} if levels else None
    out["boss_medal_choices"] = dict(sum((r["boss_medal"] for r in rows), Counter()))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("logs", nargs="+", type=Path)
    ap.add_argument("--out", type=Path)
    args = ap.parse_args()
    tier_of = tiers()
    per_log, pooled = {}, []
    for log in args.logs:
        matches = read(log, tier_of)
        rows = [r for m in matches for r in m.values()]
        pooled += rows
        per_log[log.parent.name] = {"matches": len(matches), **summarise(rows)}
    result = {"pooled": summarise(pooled), "per_log": per_log}
    text = json.dumps(result, ensure_ascii=False, indent=1)
    if args.out:
        args.out.write_text(text + "\n", encoding="utf-8")
    print(json.dumps(result["pooled"], ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()

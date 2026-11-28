"""Auto-empower rhythm statistics from Host logs (B02-S5 MOMENTUM.md §5 requests; read-only).

Usage: python -B empower_stats.py <label>=<log or dir with *.log> ... [--out result.json]
A directory reads every *.log under it (a BuildEvaluation run's native/traces); each file is its own world.

Definitions (MOMENTUM.IdleDelaySec = 5 s, as B01 MOMENTUM_LEDGER §3.2/§3.3):
- Engagement of a contender: a run of LD_HIT lines it deals or takes (contender or camp on the other side) with gaps <= 5 s;
  PvP when any hit of the run is contender-on-contender, otherwise PvE.
- Heartbeat state (1/s): PvP when the contender's last PvP hit is <= 5 s ago, else PvE when its last camp hit is, else idle.
  Ready = momentum >= EMPOWER.Threshold (60); full = momentum >= 100; below 25 / 35 = short of the cheapest / dearest
  skill cost under the default rules (skills pay 25-35).
- New PvP encounter: a PvP hit after >= 5 s without one; entry momentum = the last heartbeat at or before it (<= 1.5 s old).
- Empowers are the applied LD_EMPOWER lines (prepaid is the delivery of an earlier paid one). Interval = time between two
  empowers of the same body inside one engagement; first = first empower minus the engagement's first hit. A body is
  grouped under its most frequent host.
- Camp-only: an empower whose tagged hits (LD_HIT empower=<serial>, latest release of that source and serial) struck camps
  only.
- Reaction income: LD_REACTION lines by the trigger's source (via): basic, skill (learned:), medal (card:medal_* applying its
  own element), medal III secondary (card:medal_* applying another element), other card; 10 each (MOMENTUM.Reaction),
  +15 when the trigger holds card_reaction_refund (Y04). Compare with the reaction book of LD_MOMENTUM.
"""
from __future__ import annotations

import argparse
import bisect
import json
import re
import statistics as st
from collections import Counter, defaultdict
from pathlib import Path

KV = re.compile(r"(\w+)=(\S+)")
GAP_MS = 5000
THRESHOLD = 60.0
REACTION = 10.0
REFUND = 15.0
RELEASE_HIT_MS = 1500
MEDAL_ELEMENT = {"medal_fire": "fire", "medal_water": "water", "medal_electric": "shock", "medal_chill": "chill",
                 "medal_rot": "rot"}
BOOKS = ["basic", "combat", "skill", "reaction", "other", "idle", "spent", "blocked", "empower_spent"]
TAGS = ("LD_HEARTBEAT ", "LD_HIT ", "LD_EMPOWER ", "LD_MOMENTUM ", "LD_REACTION ", "LD_CARD ", "LD_CAST ", "LD_EVAL_CASE_BEGIN ", "LD_RELEASE ", "LD_BUILD ",
        "LD_MATCH_SUMMARY_ROW ")


def read(paths: list[Path]):
    rows = defaultdict(list)
    for path in paths:
        with path.open(encoding="utf-8", errors="replace") as f:
            for line in f:
                for tag in TAGS:
                    if tag in line:
                        d = dict(KV.findall(line.split(tag, 1)[1]))
                        d["_file"] = str(path)
                        rows[tag.strip()].append(d)
                        break
    return rows


def dist(xs, digits=1):
    if not xs:
        return {"n": 0}
    xs = sorted(xs)
    q = lambda p: xs[min(len(xs) - 1, int(p * len(xs)))]
    return {"n": len(xs), "mean": round(st.mean(xs), digits), "p25": round(q(0.25), digits),
            "median": round(st.median(xs), digits), "p75": round(q(0.75), digits)}


def pct(part, whole):
    return round(100 * part / whole, 1) if whole else None


def analyse(rows) -> dict:
    key = lambda d, who: (d["_file"], d.get(who))
    hits_of = defaultdict(list)
    pvp_hits, pve_hits = defaultdict(list), defaultdict(list)
    for h in rows["LD_HIT"]:
        t = int(h["t"])
        src_c, vic_c = h.get("src_kind") == "contender", h.get("victim_kind") == "contender"
        pvp = src_c and vic_c
        if src_c:
            hits_of[key(h, "src")].append((t, pvp))
            (pvp_hits if pvp else pve_hits)[key(h, "src")].append(t)
        if vic_c and h.get("src_kind") in ("contender", "camp"):
            hits_of[key(h, "victim")].append((t, pvp))
            (pvp_hits if pvp else pve_hits)[key(h, "victim")].append(t)
    engagements = {}
    for who, hs in hits_of.items():
        hs.sort()
        runs, cur = [], None
        for t, pvp in hs:
            if cur and t - cur["end"] <= GAP_MS:
                cur["end"] = t
                cur["pvp"] |= pvp
            else:
                cur = {"start": t, "end": t, "pvp": pvp}
                runs.append(cur)
        engagements[who] = runs
    for d in (pvp_hits, pve_hits):
        for v in d.values():
            v.sort()

    applied = [e for e in rows["LD_EMPOWER"] if e.get("outcome") == "applied"]
    hosts_by = defaultdict(Counter)
    for e in applied:
        hosts_by[key(e, "src")][e["host"]] += 1
    main_host = {who: c.most_common(1)[0][0] for who, c in hosts_by.items()}

    # 1. Intervals inside one engagement, empowers per engagement and the first empower, by host.
    acc = defaultdict(lambda: defaultdict(list))
    for who, runs in engagements.items():
        host = main_host.get(who)
        if host is None:
            continue
        times = sorted(int(e["t"]) for e in applied if key(e, "src") == who)
        for run in runs:
            inside = [t for t in times if run["start"] <= t <= run["end"] + GAP_MS]
            gaps = [(b - a) / 1000 for a, b in zip(inside, inside[1:])]
            for scope in ("all", "pvp") if run["pvp"] else ("all",):
                r = acc[host]
                r[scope + "_count"].append(len(inside))
                r[scope + "_length_s"].append((run["end"] - run["start"]) / 1000)
                r[scope + "_interval_s"] += gaps
                if inside:
                    r[scope + "_first_s"].append((inside[0] - run["start"]) / 1000)
    rhythm = {}
    for host, r in sorted(acc.items()):
        rhythm[host] = {"bodies": sum(1 for h in main_host.values() if h == host)}
        for scope in ("all", "pvp"):
            counts = r[scope + "_count"]
            rhythm[host][scope] = {"engagements": len(counts), "with_empower_pct": pct(sum(1 for c in counts if c), len(counts)),
                                   "length_s": dist(r[scope + "_length_s"]), "per_engagement": dist(counts, 2),
                                   "interval_s": dist(r[scope + "_interval_s"]), "first_s": dist(r[scope + "_first_s"])}

    # 2. Ready / full share of heartbeat seconds by state and host; 3. entry momentum of new PvP encounters.
    def last_before(lst, t):
        i = bisect.bisect_right(lst, t)
        return lst[i - 1] if i else None

    share = defaultdict(lambda: defaultdict(lambda: [0, 0, 0, 0, 0]))
    hb_by = defaultdict(list)
    for h in rows["LD_HEARTBEAT"]:
        if h.get("phase") != "Alive":
            continue
        who, t = key(h, "contender"), int(h["t"])
        m = float(h["momentum"].split("/")[0])
        hb_by[who].append((t, m))
        lp, le = last_before(pvp_hits.get(who, []), t), last_before(pve_hits.get(who, []), t)
        state = "pvp" if lp is not None and t - lp <= GAP_MS else "pve" if le is not None and t - le <= GAP_MS else "idle"
        for group in (main_host.get(who, "none"), "all"):
            cell = share[group][state]
            cell[0] += 1
            cell[1] += m >= THRESHOLD
            cell[2] += m >= 99.99
            cell[3] += m < 25
            cell[4] += m < 35
    ready = {g: {s: {"seconds": c[0], "ready_pct": pct(c[1], c[0]), "full_pct": pct(c[2], c[0]),
                     "below_25_pct": pct(c[3], c[0]), "below_35_pct": pct(c[4], c[0])} for s, c in d.items()}
             for g, d in share.items()}
    entry = defaultdict(list)
    for who, hits in pvp_hits.items():
        hts = [x[0] for x in hb_by.get(who, [])]
        prev = None
        for t in hits:
            if prev is None or t - prev > GAP_MS:
                i = bisect.bisect_right(hts, t) - 1
                if i >= 0 and t - hts[i] <= 1500:
                    m = hb_by[who][i][1]
                    entry["all"].append(m)
                    entry[main_host.get(who, "none")].append(m)
            prev = t
    entry_out = {g: {**dist(v), "ready_pct": pct(sum(1 for x in v if x >= THRESHOLD), len(v)),
                     "full_pct": pct(sum(1 for x in v if x >= 99.99), len(v)),
                     "below_50_pct": pct(sum(1 for x in v if x < 50), len(v))} for g, v in entry.items() if v}

    # By build: a BuildEvaluation side (subject:<arm> / opponent) or a BotMatch AI by its final Q/W/E actives. Casts per PvP
    # engagement (LD_CAST), starved (< 25, short of the cheapest skill) and full (100) PvP seconds with their run lengths
    # (consecutive heartbeats), the entry momentum of new PvP encounters and the income books.
    label = {}
    for c in rows["LD_EVAL_CASE_BEGIN"]:
        arm = c.get("case", "-").partition("-")[2]
        label[(c["_file"], c.get("subject"))] = "subject:" + arm
        label[(c["_file"], c.get("opponent"))] = "opponent"
    for r in rows["LD_MATCH_SUMMARY_ROW"]:
        if r.get("kind") == "AI":
            label[key(r, "contender")] = "ai:" + "+".join(s.partition("/")[0].replace("active_", "")
                                                           for s in r.get("skills", "-").split(",") if s != "-")
    casts_of = defaultdict(list)
    for c in rows["LD_CAST"]:
        casts_of[key(c, "contender")] += [int(c["t"])] * int(c.get("added", 1))
    builds = defaultdict(lambda: defaultdict(list))
    # Releases (LD_RELEASE, one per release with its kind and payment): per build, the kinds inside PvP engagements, the
    # interval between two paid releases of the same body inside one engagement, and the distinct bodies a skill release hit
    # (its LD_HIT lines of the same source within RELEASE_HIT_MS: each first native hit gives MOMENTUM.SkillHit).
    releases_of = defaultdict(list)
    for r in rows["LD_RELEASE"]:
        releases_of[key(r, "src")].append((int(r["t"]), r.get("kind", "-"), float(r.get("paid", 0)), r.get("source", "-")))
    skill_hits = defaultdict(list)
    for h in rows["LD_HIT"]:
        if h.get("src_kind") == "contender" and h.get("via", "").startswith("learned:"):
            skill_hits[(key(h, "src"), h["via"])].append((int(h["t"]), h.get("victim")))
    for v in list(releases_of.values()) + list(skill_hits.values()):
        v.sort()
    for who, runs in engagements.items():
        b = builds[label.get(who, "unlabelled")]
        rel = releases_of.get(who, [])
        for run in runs:
            if not run["pvp"]:
                continue
            inside = [r for r in rel if run["start"] - 1500 <= r[0] <= run["end"]]
            b["releases_per_pvp_engagement"].append(len(inside))
            b["paid_per_pvp_engagement"].append(sum(1 for r in inside if r[2] > 0))
            for r in inside:
                b["kind:" + r[1]].append(1)
            paid = [r[0] for r in inside if r[2] > 0]
            b["paid_interval_s"] += [(y - x) / 1000 for x, y in zip(paid, paid[1:])]
        for t, kind, paid, source in rel:
            if kind in ("cast", "health", "free") and source.startswith("learned:"):
                hits = skill_hits.get((who, source), [])
                lo = bisect.bisect_left(hits, (t,))
                victims = {v for at, v in hits[lo:] if at <= t + RELEASE_HIT_MS}
                b["skill_release_targets"].append(len(victims))
    # Shop purchases and keystones (LD_BUILD): purchases per contender, and when each body first holds 18 points in one stat.
    shop = Counter()
    keystone = defaultdict(list)
    points = defaultdict(lambda: [0] * 5)
    for r in sorted(rows["LD_BUILD"], key=lambda r: (r["_file"], int(r.get("t", 0)))):
        who = key(r, "contender")
        counts = [int(x) for x in r.get("points", "-").split(",")] if r.get("points", "-") not in ("-", "") else None
        if r.get("kind") == "ShopBuy":
            shop[who] += 1
        elif r.get("kind") == "AllocatePoints" and counts and len(counts) == 5:
            points[who] = [a + b for a, b in zip(points[who], counts)]
        elif r.get("kind") == "Respec":
            points[who] = [a - b for a, b in zip(points[who], counts)] if counts and len(counts) == 5 else [0] * 5
        reached = sum(1 for p in points[who] if p >= 18)
        while len(keystone[who]) < reached:
            keystone[who].append((int(r.get("t", 0)) / 1000, int(r.get("level", 0))))
    for who in set(shop) | set(keystone) | {k for k in label}:
        if label.get(who, "").startswith("ai:"):
            b = builds["all_ai"]
            b["shop_buys"].append(shop.get(who, 0))
            for i, (t, level) in enumerate(keystone.get(who, [])[:2]):
                b[f"keystone{i + 1}_s"].append(t)
                b[f"keystone{i + 1}_level"].append(level)
            b["keystones"].append(len(keystone.get(who, [])))
    for who, runs in engagements.items():
        b = builds[label.get(who, "unlabelled")]
        ts = sorted(casts_of.get(who, []))
        for run in runs:
            if run["pvp"]:
                n = bisect.bisect_right(ts, run["end"]) - bisect.bisect_left(ts, run["start"])
                b["casts_per_pvp_engagement"].append(n)
                b["pvp_engagement_s"].append((run["end"] - run["start"]) / 1000)
    for who, samples in hb_by.items():
        b = builds[label.get(who, "unlabelled")]
        pv = pvp_hits.get(who, [])
        runs = {"starved": [], "full": []}
        cur = {"starved": 0, "full": 0}
        prev_t = None
        for t, m in samples:
            lp = last_before(pv, t)
            in_pvp = lp is not None and t - lp <= GAP_MS
            flags = {"starved": in_pvp and m < 25, "full": in_pvp and m >= 99.99}
            if in_pvp:
                b["pvp_seconds"].append(1)
                b["starved_seconds"].append(1 if flags["starved"] else 0)
                b["full_seconds"].append(1 if flags["full"] else 0)
            for kind in runs:
                if flags[kind] and cur[kind] and t - prev_t <= 1100:
                    cur[kind] += 1
                else:
                    if cur[kind]:
                        runs[kind].append(cur[kind])
                    cur[kind] = 1 if flags[kind] else 0
            prev_t = t
        for kind in runs:
            if cur[kind]:
                runs[kind].append(cur[kind])
            b[kind + "_run_s"] += runs[kind]
    for who, hits in pvp_hits.items():
        hts = [x[0] for x in hb_by.get(who, [])]
        prev = None
        for t in hits:
            if prev is None or t - prev > GAP_MS:
                i = bisect.bisect_right(hts, t) - 1
                if i >= 0 and t - hts[i] <= 1500:
                    builds[label.get(who, "unlabelled")]["entry"].append(hb_by[who][i][1])
            prev = t
    for r in rows["LD_MOMENTUM"]:
        b = builds[label.get(key(r, "entity"), "unlabelled")]
        for book in ("basic", "combat", "skill", "reaction", "other", "blocked"):
            b["book_" + book].append(float(r.get(book, 0)))
    by_build = {}
    for name, b in sorted(builds.items()):
        income = sum(sum(b["book_" + k]) for k in ("basic", "combat", "skill", "reaction", "other"))
        pvp_s = len(b["pvp_seconds"])
        by_build[name] = {"pvp_engagements": len(b["casts_per_pvp_engagement"]),
                          "pvp_engagement_s": dist(b["pvp_engagement_s"]),
                          "casts_per_pvp_engagement": dist(b["casts_per_pvp_engagement"], 2),
                          "casts_per_pvp_minute": round(60 * sum(b["casts_per_pvp_engagement"]) / max(1, sum(b["pvp_engagement_s"])), 2)
                          if b["pvp_engagement_s"] else None,
                          "pvp_seconds": pvp_s, "starved_pct": pct(sum(b["starved_seconds"]), pvp_s),
                          "starved_run_s": dist(b["starved_run_s"]), "full_pct": pct(sum(b["full_seconds"]), pvp_s),
                          "full_run_s": dist(b["full_run_s"]), "entry_momentum": dist(b["entry"]),
                          "income_share_pct": {k: pct(sum(b["book_" + k]), income) for k in ("basic", "combat", "skill", "reaction", "other")},
                          "blocked": round(sum(b["book_blocked"]), 1),
                          "releases_per_pvp_engagement": dist(b["releases_per_pvp_engagement"], 2),
                          "paid_releases_per_pvp_engagement": dist(b["paid_per_pvp_engagement"], 2),
                          "release_kinds_in_pvp": {k[5:]: len(v) for k, v in b.items() if k.startswith("kind:")},
                          "paid_release_interval_s": dist(b["paid_interval_s"]),
                          "skill_release_targets": dist(b["skill_release_targets"], 2),
                          "skill_release_target_counts": dict(Counter(b["skill_release_targets"])),
                          "shop_buys_per_ai_match": dist(b["shop_buys"], 2),
                          "keystones_per_ai_match": dist(b["keystones"], 2),
                          "keystone1_s": dist(b["keystone1_s"]), "keystone1_level": dist(b["keystone1_level"]),
                          "keystone2_s": dist(b["keystone2_s"]), "keystone2_level": dist(b["keystone2_level"])}

    # 4. Income books and reaction income by source.
    tot = {b: round(sum(float(r.get(b, 0)) for r in rows["LD_MOMENTUM"]), 1) for b in BOOKS}
    income = sum(tot[b] for b in ("basic", "combat", "skill", "reaction", "other"))
    refunders = {key(c, "contender") for c in rows["LD_CARD"] if c.get("card") == "card_reaction_refund" and c.get("installed") == "1"}
    rx, rx_income = Counter(), Counter()
    for r in rows["LD_REACTION"]:
        via = r.get("via", "-")
        if via.startswith("basic"):
            kind = "basic"
        elif via.startswith("learned:"):
            kind = "skill"
        elif via.startswith("card:medal_"):
            kind = "medal" if MEDAL_ELEMENT.get(via[5:]) == r.get("incoming") else "medal_tier3_secondary"
        else:
            kind = "other:" + via
        rx[kind] += 1
        rx_income[kind] += REACTION
        if key(r, "trigger") in refunders:
            rx_income["y04"] += REFUND
    ledger = {"lives": len(rows["LD_MOMENTUM"]), "books": tot,
              "income_share_pct": {b: pct(tot[b], income) for b in ("basic", "combat", "skill", "reaction", "other")},
              "armed_ms": sum(int(r.get("armed_ms", 0)) for r in rows["LD_MOMENTUM"]),
              "reaction_lines_by_source": dict(rx), "reaction_income_estimate": dict(rx_income),
              "reaction_income_estimate_total": sum(rx_income.values())}

    # 5. Camp-only empowers by host (a tagged hit belongs to the latest release of its source and serial at or before it).
    releases = defaultdict(list)
    for i, e in enumerate(applied):
        releases[(e["_file"], e["src"], e["serial"])].append((int(e["t"]), i))
    for e in rows["LD_EMPOWER"]:
        if e.get("outcome") == "prepaid":
            paid = [i for i, r in enumerate(applied) if r["_file"] == e["_file"] and r["src"] == e["src"]
                    and r["life"] == e["life"] and int(r["t"]) <= int(e["t"])]
            if paid:
                releases[(e["_file"], e["src"], e["serial"])].append((int(e["t"]), paid[-1]))
    for v in releases.values():
        v.sort()
    struck = defaultdict(set)
    for h in rows["LD_HIT"]:
        if h.get("empower") in (None, "", "-", "0"):
            continue
        owners = [i for at, i in releases.get((h["_file"], h["src"], h["empower"]), []) if at <= int(h["t"])]
        if owners:
            struck[owners[-1]].add(h.get("victim_kind"))
    targets = defaultdict(Counter)
    for i, e in enumerate(applied):
        kinds = struck.get(i, set())
        t = "contender" if "contender" in kinds else "camp_only" if "camp" in kinds else "none"
        targets[e["host"]][t] += 1
        targets["all"][t] += 1
    target_out = {h: {**dict(c), "camp_only_pct": pct(c["camp_only"], sum(c.values()))} for h, c in targets.items()}
    return {"applied": len(applied), "hosts": dict(Counter(e["host"] for e in applied)),
            "processors": dict(Counter(e["processor"] for e in applied)), "rhythm_by_host": rhythm,
            "ready_by_host_state": ready, "pvp_entry_momentum": entry_out, "ledger": ledger, "targets_by_host": target_out,
            "by_build": by_build}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("inputs", nargs="+", help="label=path (a log or a directory of *.log)")
    ap.add_argument("--out", type=Path)
    args = ap.parse_args()
    out = {}
    for item in args.inputs:
        label, _, raw = item.partition("=")
        path = Path(raw)
        out[label] = analyse(read(sorted(path.rglob("*.log")) if path.is_dir() else [path]))
    text = json.dumps(out, ensure_ascii=False, indent=1)
    if args.out:
        args.out.write_text(text + "\n", encoding="utf-8")
    print(text)


if __name__ == "__main__":
    main()

"""Compare AI seats by tactic mask and persona from DEV opponent telemetry logs (OPPONENT_AI.md「同场对照」).

RunDemoOpponentCheck.ps1 -Telemetry -ExtraArguments '-LDAILegacySeats=1,3,5' (or -LDAITacticsOff=...) seats AIs that play
without some tactics beside the rest. Each AI logs one LD_AI_TACTICS line (its mask and persona); each match ends with one
LD_MATCH_SUMMARY_ROW per contender and logs one LD_DEATH_RECEIPT per death. This groups every AI's match by its mask (or
persona), reports the mean and a bootstrap 95% interval of its kills, deaths and kill/death difference, and counts the
kills between groups. Pass the logs of both seat orders so a seat's own advantage cancels out.
The numbers describe these matches; they are not balance targets.
"""

import argparse
import json
import random
import re
from pathlib import Path

FIELD = re.compile(r"(\w+)=(\S+)")
METRICS = ("kills", "deaths", "kd_diff", "level", "xp")


def fields(line, tag):
    return dict(FIELD.findall(line[line.index(tag) + len(tag):]))


def read_log(path):
    """One list of matches; a match is {contender: row} with the row's group keys, kills, deaths, level and xp."""
    seats, matches, deaths = {}, [], []
    kills_between = {}
    for line in Path(path).read_text(encoding="utf-8", errors="replace").splitlines():
        if "LD_AI_TACTICS " in line:
            row = fields(line, "LD_AI_TACTICS")
            seats[row["contender"]] = {"off": row.get("off", "0"), "persona": row.get("persona", "balanced"),
                                       "slot": int(row.get("slot", -1))}
        elif "LD_MATCH_HEADER " in line:
            matches.append({})
            deaths.append([])
        elif "LD_DEATH_RECEIPT " in line and matches:
            row = fields(line, "LD_DEATH_RECEIPT")
            deaths[-1].append((row.get("killer", "-"), row["contender"]))
        elif "LD_MATCH_SUMMARY_ROW " in line and matches:
            row = fields(line, "LD_MATCH_SUMMARY_ROW")
            if row.get("kind") != "OpponentAI" or row["contender"] not in seats:
                continue
            kills, died = int(row["kills"]), int(row["deaths"])
            matches[-1][row["contender"]] = dict(seats[row["contender"]], kills=kills, deaths=died, kd_diff=kills - died,
                                                 level=int(row["level"]), xp=int(row["xp"]), winner=row.get("winner") == "1")
    done = [(match, slain) for match, slain in zip(matches, deaths) if match]
    return [match for match, _ in done], [slain for _, slain in done], seats


def interval(values, rng, rounds=2000):
    """The mean and a bootstrap 95% interval of it."""
    if not values:
        return None
    mean = sum(values) / len(values)
    if len(values) < 2:
        return {"n": len(values), "mean": mean, "low": mean, "high": mean}
    means = sorted(sum(rng.choice(values) for _ in values) / len(values) for _ in range(rounds))
    return {"n": len(values), "mean": mean, "low": means[int(.025 * rounds)], "high": means[int(.975 * rounds) - 1]}


def compare(paths, by="off", seed=1):
    rng = random.Random(seed)
    groups, between, wins, total = {}, {}, {}, 0
    for path in paths:
        matches, deaths, seats = read_log(path)
        total += len(matches)
        for match, slain in zip(matches, deaths):
            for row in match.values():
                group = groups.setdefault(row[by], {name: [] for name in METRICS})
                for name in METRICS:
                    group[name].append(row[name])
                wins[row[by]] = wins.get(row[by], 0) + (1 if row["winner"] else 0)
            for killer, victim in slain:
                if killer in match and victim in match:
                    key = f"{match[killer][by]}>{match[victim][by]}"
                    between[key] = between.get(key, 0) + 1
    return {"matches": total, "by": by,
            "groups": {key: {name: interval(values, rng) for name, values in group.items()} for key, group in sorted(groups.items())},
            "wins": dict(sorted(wins.items())), "kills_between": dict(sorted(between.items()))}


def describe(report):
    lines = [f"{report['matches']} match(es), AI seats grouped by {report['by']}"]
    for key, group in report["groups"].items():
        parts = []
        for name in METRICS:
            row = group[name]
            parts.append(f"{name} {row['mean']:.2f} [{row['low']:.2f}, {row['high']:.2f}]")
        lines.append(f"  {key} (n={group['kills']['n']}, wins {report['wins'].get(key, 0)}): " + "; ".join(parts))
    if report["kills_between"]:
        lines.append("  kills killer>victim: " + ", ".join(f"{key} {count}" for key, count in report["kills_between"].items()))
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("logs", nargs="+", help="Telemetry.log files of DEV opponent telemetry runs")
    parser.add_argument("--by", choices=("off", "persona", "slot"), default="off")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    report = compare(args.logs, args.by, args.seed)
    print(json.dumps(report, ensure_ascii=False, indent=2) if args.json else describe(report))


if __name__ == "__main__":
    main()

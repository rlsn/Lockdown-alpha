"""Export LD_AI_SAMPLE records (schema 1 or 2) from an Unreal log as JSON Lines.

Schema 1 is the original sample, optionally with the later `ready` and `source`; schema 2 adds the decision trace
(`persona`, `win_bp`, `hurt_per_s`, `lasts_ms`, `bailed`, `errands`; OPPONENT_AI.md「决策追踪」)."""

import argparse
import json
import re
import sys
from pathlib import Path

MARKER = re.compile(r"\bLD_AI_SAMPLE schema=(\d+) (.+)$")
INTEGER_FIELDS = frozenset({
    "gen", "life", "view", "t_ms", "phase", "stage", "level", "xp", "hp_p2", "max_hp_p2",
    "momentum_p2", "max_momentum_p2", "visible_contenders", "visible_camp_members",
    "nearest_contender_cm", "nearest_camp_member_cm", "warnings", "grounds", "marked_camps",
    "airdrop", "leader_level", "turf", "mode", "reason", "body", "build",
})
FIELDS = INTEGER_FIELDS | {"schema", "contender", "poi"}
# Fields a schema-1 sample may carry or leave out (logged since the ready-skill sample).
OPTIONAL_V1 = frozenset({"ready", "source"})
TRACE_INTEGER_FIELDS = frozenset({"ready", "source", "win_bp", "hurt_per_s", "lasts_ms", "bailed"})
FIELDS_V2 = FIELDS | TRACE_INTEGER_FIELDS | {"persona", "errands"}


def parse_sample(line: str, line_number: int) -> dict | None:
    match = MARKER.search(line)
    if not match:
        return None
    schema = int(match.group(1))
    if schema not in (1, 2):
        raise ValueError(f"line {line_number}: unsupported decision sample schema {match.group(1)}")
    known = (FIELDS | OPTIONAL_V1 if schema == 1 else FIELDS_V2) - {"schema"}
    required = (FIELDS if schema == 1 else FIELDS_V2) - {"schema"}
    integers = INTEGER_FIELDS | TRACE_INTEGER_FIELDS
    values = {}
    for token in match.group(2).split():
        if "=" not in token:
            raise ValueError(f"line {line_number}: malformed sample field {token!r}")
        key, value = token.split("=", 1)
        if key in values or key not in known:
            raise ValueError(f"line {line_number}: duplicate or unknown sample field {key!r}")
        try:
            values[key] = int(value) if key in integers else value
        except ValueError:
            raise ValueError(f"line {line_number}: sample field {key!r} is not an integer: {value!r}") from None
    if not required <= values.keys():
        missing = sorted(required - values.keys())
        raise ValueError(f"line {line_number}: missing sample fields {', '.join(missing)}")
    values["schema"] = schema
    if not values["contender"] or values["gen"] < 0 or values["life"] < 0 or values["t_ms"] < 0:
        raise ValueError(f"line {line_number}: invalid sample identity or time")
    if values["level"] < 1 or values["xp"] < 0:
        raise ValueError(f"line {line_number}: invalid progression sample")
    for name in ("nearest_contender_cm", "nearest_camp_member_cm"):
        if values[name] < -1:
            raise ValueError(f"line {line_number}: invalid distance {name}")
    return values


def collect(path: Path) -> list[dict]:
    samples = []
    previous = {}
    with path.open(encoding="utf-8-sig", errors="replace") as log:
        for line_number, line in enumerate(log, start=1):
            sample = parse_sample(line, line_number)
            if sample is None:
                continue
            key = (sample["contender"], sample["gen"], sample["life"])
            prior = previous.get(key)
            if prior and (sample["t_ms"] < prior["t_ms"] or sample["xp"] < prior["xp"]):
                raise ValueError(f"line {line_number}: time or cumulative XP regressed for {key}")
            previous[key] = sample
            samples.append(sample)
    if not samples:
        raise ValueError(f"No LD_AI_SAMPLE records found in {path}")
    return samples


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path, help="Unreal log captured with LogLDAI Verbose")
    parser.add_argument("--output", type=Path, help="JSONL path (default: DecisionSamples.jsonl beside the log)")
    args = parser.parse_args(argv)
    output = args.output or args.log.with_name("DecisionSamples.jsonl")
    try:
        if output.resolve() == args.log.resolve():
            raise ValueError(f"--output {output} is the input log; choose another path")
        samples = collect(args.log)
        output.write_text("".join(json.dumps(row, separators=(",", ":")) + "\n" for row in samples), encoding="utf-8")
    except (OSError, ValueError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    print(f"Exported {len(samples)} decision samples to {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

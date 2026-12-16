"""Offline contract gate: seconds-fast static checks run before any engine start.

Economy and rotation ledger, the three acts' and the final's anchors and parameters, unit and heavy-move contracts in
the source, no runtime PrimaryAssetLabel load, and a guard against silently deleted regression tests. No engine, no
network; under two seconds.
"""

import argparse
import json
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CONTENT = "SourceData/Demo/content.json"
WORLD = "Content/Lockdown/Data/Demo/world.json"
GRAMMAR_SOURCES = {
    "area": "Source/Lockdown/Private/Combat/LDSkillCraft.cpp",
    "heavy": "Source/Lockdown/Private/Character/LDCastLook.cpp",
}
TEST_ROOTS = ("Source/LockdownTests", "Scripts")
# P1-E: runtime code never loads a PrimaryAssetLabel object. In a game process each reload re-registers the label's rules
# (UPrimaryDataAsset::PostLoad -> UPrimaryAssetLabel::UpdateAssetBundleData -> UAssetManager::SetPrimaryAssetRules) and
# logs "Duplicate Rule overrides found for asset PrimaryAssetLabel:...", which fails the telemetry gate. Labels are read
# from the asset registry instead (ULDImpactFxSubsystem::RuntimeLabelLayers). Probes are capture tools, not the game.
RUNTIME_SOURCE = "Source/Lockdown"
RUNTIME_LABEL_EXEMPT = ("Source/Lockdown/Private/Probes/",)
LABEL_LOAD = re.compile(r"\bUPrimaryAssetLabel\s*[*&>]|Engine/PrimaryAssetLabel\.h")

# Upper bound of one full clear of every segment's active camps, from the world.json roster (see camp_pool_xp). A
# regression ceiling about 15% over the approved 2026-12-16 reward-retune ledger (30,285 XP): raising it needs an explicit,
# reviewed reason.
CAMP_POOL_CEILING_XP = 34800

# Regression tests removed on purpose: name -> reason. A deletion not listed here fails the gate.
ALLOWED_REMOVED_TESTS = {}

AUTOMATION_TEST = re.compile(r'IMPLEMENT_\w*AUTOMATION_TEST\(\s*\w+\s*,\s*"([^"]+)"')
TRIAL = re.compile(r'\bTrial\(\s*TEXT\("([^"]+)"\)')
PYTHON_TEST = re.compile(r'^\s*def (test_\w+)\(')


def load_json(root, name):
    return json.loads((root / name).read_text(encoding="utf-8-sig"))


def param(parameters, key):
    value = parameters.get(key)
    if isinstance(value, dict):
        value = value.get("value")
    if not isinstance(value, (int, float)):
        raise KeyError(f"content parameter {key} is missing or not a number")
    return value


def camp_pool_xp(content, world):
    """One full clear of the top ActivePerSegment camps in each timed segment, at the segment's last growth stage.

    A high tier not open yet stands in at the richest Mid camp (CAMP.*OpenSegment, segments counted from 1)."""
    p = content["parameters"]
    monsters = {m["id"]: m for m in content["camps"]["monsters"]}
    anchors = {a["id"] for a in world["anchors"] if a.get("kind") == "Camp"}
    opens = {"Upper": param(p, "CAMP.UpperOpenSegment"), "Elite": param(p, "CAMP.EliteOpenSegment"),
             "Ancient": param(p, "CAMP.AncientOpenSegment")}

    def camp_xp(monster):
        return param(monster, "reward_xp") * monster["count_per_camp"]

    mids = [camp_xp(m) for m in monsters.values() if m["tier"] == "Mid"]
    stand_in = max(mids) if mids else 0
    per_segment = param(p, "CAMP.GrowthStagesPerSegment")
    ratio = param(p, "CAMP.GrowthRewardXPRatioPerStage")
    active = int(param(p, "CAMP.ActivePerSegment"))
    total = 0.
    for segment in (1, 2, 3):
        stage = min(segment * per_segment - 1, param(p, "CAMP.GrowthMaxStage"))
        values = []
        for placement in content["camps"]["placements"]:
            if placement["anchor_id"] not in anchors:
                continue
            monster = monsters[placement["monster_id"]]
            locked = monster["tier"] in opens and segment < opens[monster["tier"]]
            values.append(stand_in if locked else camp_xp(monster))
        total += sum(sorted(values, reverse=True)[:active]) * (1. + ratio * stage)
    return int(round(total))


def check_economy(content, world):
    errors = []
    p = content["parameters"]

    def expect(ok, text):
        if not ok:
            errors.append(text)

    expect(param(p, "CAMP.ActivePerSegment") == 32, "CAMP.ActivePerSegment must be 32 (hungry rotation)")
    expect(param(p, "CAMP.ActiveQuadrantLower") >= 2, "CAMP.ActiveQuadrantLower must be at least 2 (no starving quadrant)")
    expect(param(p, "CAMP.EliteOpenSegment") >= 3,
           "CAMP.EliteOpenSegment must be at least 3 (Upper and Elite never open together in F2)")
    thresholds = content["progression"]["xp_thresholds"]
    expect(len(thresholds) >= 16 and thresholds[15] >= 8500, "the L16 cumulative XP threshold must be at least 8500")
    expect(param(p, "AI.XPBonus") <= 0.28, "AI.XPBonus must not exceed 0.28")
    pool = camp_pool_xp(content, world)
    expect(pool <= CAMP_POOL_CEILING_XP,
           f"the three segments' active camp XP pool is {pool}, over the ceiling {CAMP_POOL_CEILING_XP}")
    return errors


def check_objectives(content, world):
    errors = []
    p = content["parameters"]
    ids = {a["id"] for a in world["anchors"]}
    if "capture" not in ids:
        errors.append("world.json has no capture anchor")
    if not any(i.startswith("final_delivery_") for i in ids):
        errors.append("world.json has no final_delivery_* anchor")
    if sum(1 for i in ids if i.startswith("locker_")) < 2:
        errors.append("world.json needs at least two locker_* anchors (F2 cold locker, F3 dock)")
    for key, least in (("OBJECTIVE.ArenaMinOpenSec", 10), ("OBJECTIVE.ArenaFloorDamage", 100), ("OBJECTIVE.EscortSec", 50)):
        if param(p, key) < least:
            errors.append(f"{key} must be at least {least}")
    return errors


def check_grammar(content, sources):
    errors = []
    p = content["parameters"]
    if param(p, "COMBAT.CommitDisplaceCm") < 300:
        errors.append("COMBAT.CommitDisplaceCm (the gameplay heavy-move push) must be at least 300 cm, apart from the 150 cm look")
    if param(p, "SKILL.AceWallStunSec") * 1000. < 600.:
        errors.append("SKILL.AceWallStunSec must be at least 600 ms")
    if "Sqrt" not in sources.get("area", ""):
        errors.append(f"{GRAMMAR_SOURCES['area']}: a radial area bonus must scale the radius by a square root")
    if "CommitDisplaceCm" not in sources.get("heavy", ""):
        errors.append(f"{GRAMMAR_SOURCES['heavy']}: the heavy-move gate must read COMBAT.CommitDisplaceCm, not the look threshold")
    return errors


def runtime_sources(root):
    """Every runtime header and source outside RUNTIME_LABEL_EXEMPT, by repository-relative posix path."""
    out = {}
    for path in sorted((root / RUNTIME_SOURCE).rglob("*")):
        if path.suffix not in (".cpp", ".h") or not path.is_file():
            continue
        rel = path.relative_to(root).as_posix()
        if not rel.startswith(RUNTIME_LABEL_EXEMPT):
            out[rel] = path.read_text(encoding="utf-8-sig", errors="replace")
    return out


def check_runtime_labels(sources):
    return [f"{path}: runtime code must not load a PrimaryAssetLabel (it re-registers the label's rules on every reload); "
            "read its layers with ULDImpactFxSubsystem::RuntimeLabelLayers"
            for path, text in sorted(sources.items()) if LABEL_LOAD.search(text)]


def removed_tests(diff_text):
    """Test names deleted by a unified diff and not added back anywhere in it."""
    removed, added = set(), set()
    for line in diff_text.splitlines():
        if line.startswith(("---", "+++")):
            continue
        if line.startswith("-"):
            target = removed
        elif line.startswith("+"):
            target = added
        else:
            continue
        body = line[1:]
        for pattern in (AUTOMATION_TEST, TRIAL, PYTHON_TEST):
            target.update(pattern.findall(body))
    return removed - added


def check_removed_tests(root, base):
    resolved = subprocess.run(["git", "-C", str(root), "rev-parse", "--verify", "--quiet", base + "^{commit}"],
                              capture_output=True, text=True)
    if resolved.returncode != 0:
        print(f"WARNING: base {base} does not resolve; the deleted-test guard is skipped.")
        return []
    diff = subprocess.run(["git", "-C", str(root), "diff", "--no-color", "--unified=0", base, "--", *TEST_ROOTS],
                          capture_output=True, text=True, encoding="utf-8", errors="replace")
    if diff.returncode != 0:
        return [f"git diff against {base} failed: {diff.stderr.strip()}"]
    return [f"regression test '{name}' was deleted since {base}; restore it or register the reason in ALLOWED_REMOVED_TESTS"
            for name in sorted(removed_tests(diff.stdout) - set(ALLOWED_REMOVED_TESTS))]


def run(root, base, skip_git=False):
    content = load_json(root, CONTENT)
    world = load_json(root, WORLD)
    sources = {key: (root / path).read_text(encoding="utf-8-sig") if (root / path).is_file() else ""
               for key, path in GRAMMAR_SOURCES.items()}
    errors = [f"{path} is missing; the grammar contract cannot be read" for key, path in GRAMMAR_SOURCES.items()
              if not sources[key]]
    errors += check_economy(content, world) + check_objectives(content, world) + check_grammar(content, sources)
    errors += check_runtime_labels(runtime_sources(root))
    if not skip_git:
        errors += check_removed_tests(root, base)
    return errors


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--base", default="origin/main")
    parser.add_argument("--skip-git", action="store_true", help="leave out the deleted-test guard")
    args = parser.parse_args(argv)
    started = time.perf_counter()
    errors = run(args.root, args.base, args.skip_git)
    for error in errors:
        print("FAIL " + error)
    elapsed = time.perf_counter() - started
    if errors:
        print(f"Offline contracts failed ({len(errors)}) in {elapsed:.2f} s.")
        return 1
    print(f"Offline contracts passed in {elapsed:.2f} s.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

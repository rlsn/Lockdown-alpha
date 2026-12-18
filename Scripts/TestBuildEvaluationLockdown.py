"""Lockdown adapter tests (Scripts/BuildEvaluationLockdown.py): capabilities from the runtime catalog, plan admission,
native input, evidence judging over synthetic authority traces, canonical replay events and run identity.

The synthetic traces exercise the adapter's parsing and refusals; they are not game evidence. Native Cases run in
RunBuildEvaluation.ps1.
"""

import hashlib
import json
import copy
import re
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import BuildEvaluation as core  # noqa: E402
import BuildEvaluationLockdown as lockdown  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
S, O, H, CAMP = "1" * 32, "2" * 32, "3" * 32, "4" * 32
CONTENT_ROOT = hashlib.sha256((ROOT / "Content/Lockdown/Data/Demo/manifest.json").read_bytes()).hexdigest()
# 1673 XP reaches level 8 (Phase 2D curve): Q from the start, W from level 2 and E from level 5.
SUPPLY = 1673
# The stats' design order (ascending native id), the order of every per-stat row and points= list.
STATS = ("stat_physique", "stat_thick_skin", "stat_strength", "stat_brains", "stat_agility")


# Supply to level 8: one level card for each card-offer level crossed (L2, L4, L6 and L8 under OfferEveryLevels = 2).
LEVEL8_CARDS = ("build_blaze", "card_live_wire", "card_third_breath", "card_hang_on")


def stat_points(*points):
    return [{"id": stat, "points": value} for stat, value in zip(STATS, points)]


# The production deliveries of every unlocked slot (LDProgression::DefaultDelivery).
DEFAULTS = {"Q": "craft_q_targeted", "W": "craft_w_ground", "E": "craft_e_directional"}
BUILDS = {
    "subject": {"actives": [{"id": DEFAULTS[slot], "slot": slot} for slot in "QWE"], "stat_points": stat_points(1, 0, 2, 0, 2)},
    "opponent": {"actives": [{"id": DEFAULTS[slot], "slot": slot} for slot in "QWE"], "stat_points": stat_points(1, 2, 0, 2, 0)},
}


def manifest(subject=None, opponent=None, sample="legal_search", supply=SUPPLY, design="paired_arms"):
    subject = {} if subject is None else subject
    opponent = {} if opponent is None else opponent
    reference = {"build": [{"step": "allocate_points", "at": "opening_rest", "points": {"stat_strength": 3}},
                           {"step": "allocate_points", "at": "field", "points": {"stat_physique": 21}}]}
    arms = [{"id": "ref", "plan": {"subject": reference, "opponent": {}}},
            {"id": "t", "plan": {"subject": subject, "opponent": opponent}}]
    return {"schema": core.MANIFEST_SCHEMA, "schema_version": core.MANIFEST_SCHEMA_VERSION,
            "experiment": {"id": "lockdown-test", "hypothesis": "adapter test"},
            "adapter": {"module": "BuildEvaluationLockdown", "id": "lockdown-demo"},
            "scenario": {"kind": "duel_site", "parameters": {"site": "capture", "duel_timeout_ms": 45000,
                                                             "supply_xp": {"subject": supply, "opponent": supply}}},
            "sample_class": sample, "assumptions": ["test supply"],
            "design": {"kind": design, "reference": "ref", "arms": arms},
            "blocks": {"root_seed": "7", "splits": {"search": 0, "confirm": 1}, "sides": 2},
            "metrics": {"primary": "duel_score", "secondary": ["damage_dealt_hp"], "material_difference": None},
            "budget": {"class": "standard", "max_cases": 10, "case_wall_timeout_s": 120, "run_wall_timeout_s": 600,
                       "max_case_events": 200000, "max_run_disk_bytes": 2 * core.GiB, "max_root_disk_bytes": 6 * core.GiB}}


def contender(role, slot, contender_id, hp=31000, body=True, **rest):
    row = {"role": role, "slot": slot, "contender": contender_id, "progression_valid": True, "level": 6, "xp": SUPPLY,
           "unspent_points": 0, **copy.deepcopy(BUILDS[role]),
           "has_body": body, "hp_p2": hp, "max_hp_p2": 62000, "momentum_p2": 0, "max_momentum_p2": 0, "profile_bound": True,
           "profile_phase": "Engaging", "profile_failure": "", "supply_xp": SUPPLY, "supply_status": "Granted",
           "planned_steps": 0, "steps_committed": 0, "cards": []}
    row.update(rest)
    return row


def result(kind="kill", victim="opponent", killer="subject", status="Completed", **rest):
    out = {"schema": lockdown.NATIVE_RESULT_SCHEMA, "schema_version": lockdown.NATIVE_RESULT_SCHEMA_VERSION,
           "run_id": "r", "case_id": "c000a-t", "seed": "7",
           "status": status, "reason": "", "generation": 2, "content_root": CONTENT_ROOT, "started_at_ms": 5000, "ended_at_ms": 20000,
           "outcome": {"kind": kind, "victim": victim if kind == "kill" else "", "killer": killer if kind == "kill" else "",
                       "t_ms": 15000 if kind == "kill" else 45000},
           "contenders": [contender("subject", 0, S), contender("opponent", 1, O, hp=0, body=False)],
           "trace": "traces/c000a-t.log", "trace_lines": 10}
    out.update(rest)
    return out


def hit(t, src, victim, dmg, absorbed, lost, before, after, monster="-"):
    return (f"LD_HIT t={t} src={src} src_kind={'camp' if src == CAMP else 'contender'} src_monster={monster} credit={src} "
            f"victim={victim} victim_life=1 victim_kind=contender victim_monster=- via=basic class=basic type=physical "
            f"dmg={dmg} absorbed={absorbed} hp_lost={lost} hp={before}->{after} max_hp=620.00 shield=0.00->0.00 amp_bp=10000 "
            f"resist=0.00 crit=0 protected=0 periodic=0 reflect=0 added=0 controls=- vamp=0.00 lethal={1 if after == '0.00' else 0} pool_bp=0")


def heartbeat(t, contender_id, pos, hp="620.00/620.00"):
    return (f"LD_HEARTBEAT t={t} contender={contender_id} phase=Alive life=1 pos={pos} hp={hp} momentum=50.00/100.00 shield=0.00 "
            f"level=6 xp={SUPPLY} pending=0 order=- order_at=- action=- statuses=- protected_until=0 respawn_at=0")


def delivery(t, contender_id, slot, row, forgot="-", level=1):
    return (f"LD_BUILD t={t} contender={contender_id} kind=SetDelivery card={row} slot={slot} points=- unspent=0 level={level} "
            f"forgot={forgot} refunded=0 awarded=+0 ordinal=0 reclaimed=-")


def trace(*extra, drop=()):
    lines = [
        ("begin", f"LD_EVAL_CASE_BEGIN case=c000a-t index=0 seed=7 subject={S} opponent={O}"),
        ("start", "LD_MATCH_STARTED generation=2 contenders=3 started_at_ms=0 rest_ends_at_ms=5000"),
        ("s_fill_q", delivery(33, S, "Q", DEFAULTS["Q"])),
        ("o_fill_q", delivery(33, O, "Q", DEFAULTS["Q"])),
        ("field", "LD_FIELD_ENTER generation=2 segment=0 at_ms=5000 field_t_ms=0 final=0"),
        ("s_spawn", f"LD_EVAL_FIELD_SPAWN t=5000 generation=2 contender={S} life=2 pos=100,0,0"),
        ("o_spawn", f"LD_EVAL_FIELD_SPAWN t=5000 generation=2 contender={O} life=2 pos=-100,5,0"),
        ("s_reward", f"LD_REWARD t=60 contender={S} cause=dev_fixture role=recipient xp=1673 xp_after=1673 level=1->8 "),
        ("s_level", f"LD_LEVEL_UP t=60 contender={S} level=1->8 choices_earned=2 unspent_points=5"),
        ("o_reward", f"LD_REWARD t=60 contender={O} cause=dev_fixture role=recipient xp=1673 xp_after=1673 level=1->8 "),
        ("o_level", f"LD_LEVEL_UP t=60 contender={O} level=1->8 choices_earned=2 unspent_points=5"),
        ("s_fill_w", delivery(5033, S, "W", DEFAULTS["W"], level=8)),
        ("o_fill_w", delivery(5033, O, "W", DEFAULTS["W"], level=8)),
        ("s_fill_e", delivery(5283, S, "E", DEFAULTS["E"], level=8)),
        ("o_fill_e", delivery(5283, O, "E", DEFAULTS["E"], level=8)),
        ("s_points", f"LD_BUILD t=5300 contender={S} kind=AllocatePoints card=- slot=- points=1,0,2,0,2 unspent=0 level=6"),
        ("o_points", f"LD_BUILD t=5300 contender={O} kind=AllocatePoints card=- slot=- points=1,2,0,2,0 unspent=0 level=6"),
        ("s_heartbeat", heartbeat(6000, S, "100,0,0")),
        ("o_heartbeat", heartbeat(6000, O, "-100,5,0")),
        ("s_cast", f"LD_CAST t=9500 contender={S} life=2 casts=1 added=1"),
        ("o_cast", f"LD_CAST t=10500 contender={O} life=2 casts=1 added=1"),
        ("hit1", hit(10000, S, O, "100.00", "0.00", "100.00", "620.00", "520.00")),
        ("hit2", hit(11000, O, S, "50.00", "10.00", "40.00", "620.00", "580.00")),
        ("lethal", hit(20000, S, O, "600.00", "0.00", "520.00", "520.00", "0.00")),
        ("death", f"LD_DEATH_RECEIPT contender={O} life=1 respawn_at_ms=35000 t=20000 killer={S} cause=Contender fatal=basic fatal_body={S} assisters=- no_reward=None victim_level=6"),
        ("death_reward", f"LD_REWARD t=20000 contender={S} cause=death role=killer xp=140 xp_after=1130 level=6->6 victim={O} victim_life=1 victim_kind=contender"),
        ("late_heartbeat", heartbeat(21000, S, "101,0,0", hp="580.00/620.00")),
    ]
    lines = [line for key, line in lines if key not in drop]
    return "\n".join(lines + list(extra)) + "\n"


NO_CASTS = ("s_cast", "o_cast")


# Workshop: the subject owns its build. The level cards arrive with the supply in the opening rest, where Q changes to the
# ground delivery, three points go to strength, build_blaze goes onto Q, comes off, Y25 goes onto the body with fire and
# build_blaze goes back onto Q; on the field (points only) the other 21 go to physique: every one of the 24 points 1673 XP
# earns.
WORKSHOP = {
    "level_cards": list(LEVEL8_CARDS),
    "build": [
        {"step": "deliver", "at": "opening_rest", "delivery": "craft_q_ground", "slot": "Q"},
        {"step": "allocate_points", "at": "opening_rest", "points": {"stat_strength": 3}},
        {"step": "install", "at": "opening_rest", "card": "build_blaze", "target": "craft_q_ground"},
        {"step": "uninstall", "at": "opening_rest", "card": "build_blaze"},
        {"step": "install", "at": "opening_rest", "card": "card_live_wire", "target": "body", "element": "fire"},
        {"step": "install", "at": "opening_rest", "card": "build_blaze", "target": "craft_q_ground"},
        {"step": "allocate_points", "at": "field", "points": {"stat_physique": 21}},
    ],
}
REWARD_LINE = f"LD_REWARD t=60 contender={S} cause=dev_fixture role=recipient xp=1673 xp_after=1673 level=1->8 "
PRESET_LINE = f"LD_EVAL_CARD_PRESET t=10 contender={S} ticket=1 cards={','.join(LEVEL8_CARDS)}"


def build_line(t, kind, card="-", points="-", unspent=0, level=1):
    return (f"LD_BUILD t={t} contender={S} kind={kind} card={card} slot=- points={points} unspent={unspent} level={level} forgot=- "
            f"refunded=0 paid=0 ordinal=0 reclaimed=-")


def card_line(t, kind, card="-", serial=0, installed="0", target="-"):
    return (f"LD_CARD t={t} contender={S} kind={kind} card={card} serial={serial} installed={installed} target={target} stored=- "
            f"reclaimed=- rerolls=3 capacity=0/7")


WORKSHOP_LINES = {
    "field_enter": "LD_FIELD_ENTER generation=2 segment=0 at_ms=5000 field_t_ms=0 final=0",
    "w_deliver": delivery(100, S, "Q", "craft_q_ground", forgot=DEFAULTS["Q"]),
    "w_points": build_line(200, "AllocatePoints", points="0,0,3,0,0"),
    "w_skip": card_line(40, "SkipCards"),
    "w_level": f"LD_LEVEL_UP t=60 contender={S} level=1->8 choices_earned=2 unspent_points=21 card_offers=0",
    "w_encore_1": card_line(400, "InstallCard", "build_blaze", 1, "1", "Skill:craft_q_ground"),
    "w_off": card_line(410, "UninstallCard", "build_blaze", 1, "0"),
    "w_wire": card_line(420, "InstallCard", "card_live_wire", 2, "1", "Body:Fire"),
    "w_encore": card_line(430, "InstallCard", "build_blaze", 1, "1", "Skill:craft_q_ground"),
    "w_body": build_line(5500, "AllocatePoints", points="21,0,0,0,0", level=8),
}


def workshop_trace(*extra, drop=(), replace=None, preset=PRESET_LINE):
    lines = dict(WORKSHOP_LINES, **(replace or {}))
    text = trace(*[line for key, line in lines.items() if key not in drop], *extra, drop=("field", "s_points", "s_level"))
    return text.replace(REWARD_LINE, preset + "\n" + REWARD_LINE) if preset else text


def card(name, serial, installed=False, target_kind="None", target_id="", element="None"):
    return {"id": name, "serial": serial, "installed": installed, "target_kind": target_kind, "target_id": target_id,
            "element": element}


def workshop_cards():
    return [
        card("build_blaze", 1, True, "Skill", "craft_q_ground"),
        card("card_live_wire", 2, True, "Body", "", "Fire"),
        card("card_third_breath", 3),
        card("card_hang_on", 4),
    ]


def workshop_result(**subject):
    value = result()
    value["contenders"][0].update(dict({"planned_steps": 7, "steps_committed": 7, "stat_points": stat_points(21, 0, 3, 0, 0),
                                        "cards": workshop_cards(),
                                        "actives": [{"id": "craft_q_ground", "slot": "Q"}, {"id": DEFAULTS["W"], "slot": "W"},
                                                    {"id": DEFAULTS["E"], "slot": "E"}]}, **subject))
    return value


class AdapterCase(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.caps = lockdown.describe(ROOT)
        cls.content = json.loads((ROOT / "Content/Lockdown/Data/Demo/demo_content.json").read_text(encoding="utf-8"))

    def evidence(self, value=None, text=None, plan_manifest=None, case=None, count_lines=True):
        case = case or {"case_id": "c000a-t", "seed": "7", "arm": "t", "block": "c000a", "side": 0}
        text = text if text is not None else trace()
        value = dict(value or result())
        if count_lines:
            value["trace_lines"] = len(text.splitlines())
        return lockdown.case_evidence(case, plan_manifest or manifest(), self.caps, value, text)


class CapabilitiesTest(AdapterCase):
    def test_capabilities_are_the_runtime_catalog(self):
        manifest_bytes = (ROOT / "Content/Lockdown/Data/Demo/manifest.json").read_bytes()
        self.assertEqual(self.caps["content"]["digest"], hashlib.sha256(manifest_bytes).hexdigest(),
                         "the content digest is the native catalog root")
        actives = {row["id"] for row in self.content["abilities"]}
        stats = {row["id"] for row in self.content["stats"]}
        cards = {row["id"]: row for row in self.content["cards"]}
        self.assertEqual(set(self.caps["mechanics"]), set(actives) | stats | set(cards))
        self.assertTrue(all(row["status"] == "Supported" for row in self.caps["mechanics"].values()))
        for active in actives:
            self.assertEqual((self.caps["mechanics"][active]["kind"], self.caps["mechanics"][active]["slot"]),
                             ("delivery", active.split("_")[1].upper()))
        self.assertTrue(all(self.caps["mechanics"][stat]["kind"] == "stat" for stat in stats))
        for name, row in cards.items():
            mechanic = self.caps["mechanics"][name]
            self.assertEqual((mechanic["kind"], mechanic["form"], mechanic["type"], mechanic["vocab"]),
                             ("card", row["form"], row["type"], row["vocab"]))
        self.assertEqual(self.caps["mechanics"]["card_live_wire"]["choose_element"], ["fire", "water", "electric", "chill", "rot"],
                         "Y25 chooses an element")
        self.assertEqual(self.caps["content"]["cards"], len(cards))
        self.assertEqual(set(self.caps["decisions"]),
                         {"set_delivery", "preset_level_cards", "breakout_preset", "empower_host",
                          "allocate_points", "install_card", "uninstall_card", "respec_points"})
        self.assertTrue(all(row["description"] for row in self.caps["decisions"].values()))
        for decision, reason in lockdown.UNPLANNABLE.values():
            self.assertNotIn(decision, self.caps["decisions"], "NPC, forget and card offer picks are never plannable")
            self.assertTrue(reason)
        self.assertEqual(self.caps["decisions"]["preset_level_cards"]["sample_classes"], ["diagnostic"])
        duel = self.caps["scenarios"]["duel_site"]
        self.assertIn("capture", duel["parameters"]["site"])
        self.assertEqual(duel["parameters"]["duel_timeout_ms"][1],
                         min(self.content["parameters"]["MATCH.FieldSegmentSec"][0]["ms"], self.content["boss"]["appear_at"]["ms"]) - 1)
        self.assertEqual(duel["parameters"]["open_slots"], 1)
        self.assertEqual(duel["parameters"]["stat_design_order"], list(STATS))
        self.assertEqual((duel["parameters"]["opening_points"], duel["parameters"]["points_per_level"]),
                         (self.content["parameters"]["GROWTH.OpeningPoints"], self.content["parameters"]["GROWTH.PointsPerLevel"]))
        self.assertEqual(duel["evidence_level"], "NativeSpatial")
        self.assertEqual(lockdown.level_for(self.content["progression"], 459), 4)
        self.assertEqual(lockdown.level_for(self.content["progression"], 458), 3)

    def test_card_fits_are_the_native_skill_compile_pairs(self):
        # The native skill-compile golden (LDSkillCompileGoldenTests) lists every crafted blank with each build card
        # LDSkillCraft::Fits it: the adapter's fits are exactly those pairs.
        golden = (ROOT / "Source/LockdownTests/Golden/SkillCompile.txt").read_text(encoding="utf-8")
        native = set(re.findall(r"^(craft_\w+) \+ (\w+) x1$", golden, re.MULTILINE))
        rows = self.caps["mechanics"]
        mirrored = {(blank, card) for card, row in rows.items() if row["kind"] == "card"
                    for blank, host in rows.items() if host["kind"] == "delivery" and host["target_mode"] in row["fits"]}
        self.assertTrue(native)
        self.assertEqual(mirrored, native)

    def test_skill_costs_are_the_native_compile_golden(self):
        # The native skill-compile golden lists every crafted blank with one and two copies of each build card it fits and the
        # momentum the compile charges (LDSkillCraft::Compose: craft_cost momentum, the component copies of a completed recipe
        # waived, paid up to a full bar): the adapter's skill_costs charges exactly that.
        golden = (ROOT / "Source/LockdownTests/Golden/SkillCompile.txt").read_text(encoding="utf-8")
        rows = re.findall(r"^(craft_\w+) \+ (\w+) x(\d)\n  target [^\n]*\n  cost=(\d+) ", golden, re.MULTILINE)
        self.assertTrue(rows)
        for blank, card, copies, cost in rows:
            with self.subTest(blank=blank, card=card, copies=copies):
                self.assertEqual(lockdown.skill_costs(self.content, blank, [card] * int(copies))["paid_momentum_p2"], int(cost))

    def test_completed_recipes_waive_their_component_copies(self):
        # 配方 1C: 吸血 x2 completes 吸血鬼, whose two copies pay no momentum; a third copy pays its own.
        leech = self.caps["mechanics"]["build_leech"]["momentum_cost_p2"]
        bare = lockdown.skill_costs(self.content, "craft_q_targeted", [])["momentum_cost_p2"]
        costs = [lockdown.skill_costs(self.content, "craft_q_targeted", ["build_leech"] * copies) for copies in (1, 2, 3)]
        self.assertGreater(leech, 0)
        self.assertEqual([row["momentum_cost_p2"] for row in costs], [bare + leech, bare, bare + leech])
        self.assertEqual((costs[1]["recipes"], costs[1]["waived"], costs[1]["waived_momentum_p2"]),
                         (["recipe_vampire"], [True, True], 2 * leech))
        # The bound health and the windup are waived too; 血契's hp_cost is no craft cost.
        self.assertEqual([lockdown.skill_costs(self.content, "craft_q_targeted", ["build_pump"] * copies)["bound_hp_bp"]
                          for copies in (1, 2)], [self.caps["mechanics"]["build_pump"]["bound_hp_bp"], 0])
        pact = lockdown.skill_costs(self.content, "craft_q_targeted", ["build_blood_pact"])
        letting = lockdown.skill_costs(self.content, "craft_q_targeted", ["build_blood_pact", "build_leech"])
        self.assertEqual((letting["recipes"], letting["windup_ms"], letting["momentum_cost_p2"]), (["recipe_bloodletting"], 0, bare))
        self.assertGreater(pact["windup_ms"], 0)
        self.assertGreater(self.caps["mechanics"]["build_blood_pact"]["hp_cost_bp"], 0)
        # Two independent recipes both complete (the one 引力 counts toward each); a wider one supersedes the one it contains.
        both = lockdown.skill_costs(self.content, "craft_q_ground", ["build_gravity", "build_ice", "build_ice"], [None, "fire", "water"])
        self.assertEqual((both["recipes"], both["waived"]), (["recipe_black_hole", "recipe_whirlpool"], [True, True, True]))
        wide = lockdown.skill_costs(self.content, "craft_q_ground", ["build_gravity", "build_gravity", "build_ice"], [None, None, "fire"])
        self.assertEqual(wide["recipes"], ["recipe_event_horizon"])
        recipes = {row["id"]: row for row in self.content["recipes"]}
        self.assertTrue(lockdown.recipe_supersedes(recipes["recipe_event_horizon"], recipes["recipe_black_hole"]))
        self.assertFalse(lockdown.recipe_supersedes(recipes["recipe_black_hole"], recipes["recipe_event_horizon"]))
        self.assertEqual(set(self.caps["recipes"]), set(recipes))
        self.assertTrue(self.caps["recipes"]["recipe_vampire"]["waives_component_craft_cost"])


class PlanTest(AdapterCase):
    def requirements(self, subject, supply=SUPPLY):
        return lockdown.requirements(manifest()["scenario"] | {"parameters": {**manifest()["scenario"]["parameters"],
                                                                                  "supply_xp": {"subject": supply, "opponent": supply}}},
                                     {"subject": subject, "opponent": {}},
                                     self.caps)

    def plan_cases(self, subject, sample="legal_search"):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "m.json"
            path.write_text(json.dumps(manifest(subject=subject, sample=sample)), encoding="utf-8")
            run = Path(temp) / "run"
            _, cases = core.plan(path, run, ROOT)
            return cases, (run / "native_input.json").exists()

    def test_duel_timeout_cannot_reach_the_next_rest(self):
        scenario = manifest()["scenario"]
        end = self.content["parameters"]["MATCH.FieldSegmentSec"][0]["ms"]
        scenario["parameters"]["duel_timeout_ms"] = end - 1
        self.assertEqual(lockdown.scenario_problems(scenario, self.caps), [])
        scenario["parameters"]["duel_timeout_ms"] = end
        self.assertTrue(any("duel_timeout_ms" in problem for problem in lockdown.scenario_problems(scenario, self.caps)))

    def test_clear_camps_reaches_native_and_must_be_evidenced(self):
        scenario = manifest()["scenario"]
        scenario["parameters"]["clear_camps"] = "yes"
        self.assertTrue(any("clear_camps" in problem for problem in lockdown.scenario_problems(scenario, self.caps)))
        cleared = manifest()
        cleared["scenario"]["parameters"]["clear_camps"] = True
        self.assertEqual(lockdown.scenario_problems(cleared["scenario"], self.caps), [])
        case = [{"case_id": "c000a-t", "seed": "7", "arm": "t", "side": 0}]
        self.assertTrue(lockdown.native_input("run-1", cleared, self.caps, case)["cases"][0]["clear_camps"])
        self.assertNotIn("clear_camps", lockdown.native_input("run-1", manifest(), self.caps, case)["cases"][0],
                         "an uncleared input stays byte-identical")
        line = "LD_EVAL_CAMPS_CLEARED groups=64 members=150 field_t_ms=50"
        self.assertIn("CampsNotCleared", self.evidence(plan_manifest=cleared)["reason"])
        self.assertEqual(self.evidence(text=trace(line), plan_manifest=cleared)["status"], "Completed")
        self.assertIn("TraceIncomplete", self.evidence(text=trace(line))["reason"], "a clear nobody planned")

    def test_shipped_manifests_are_admitted_by_current_capabilities(self):
        paths = sorted((ROOT / "Scripts" / "BuildEvaluationManifests").glob("*.json"))
        self.assertTrue(paths)
        for path in paths:
            value = core.validate_manifest(core.read_json(path))
            for arm in value["design"]["arms"]:
                with self.subTest(manifest=path.name, arm=arm["id"]):
                    needs = lockdown.requirements(value["scenario"], arm["plan"], self.caps)
                    self.assertEqual(needs["problems"], [], "shipped experiments must satisfy current plan rules")
                    self.assertEqual(core.admit_arm(
                        self.caps, self.caps["scenarios"][value["scenario"]["kind"]], value, arm, lockdown), [],
                        "shipped experiments must use supported mechanics and decisions")

    def test_breakout_manifest_runs_every_sample_against_a_bare_build(self):
        # #287 §7.6: each DEV breakout sample (breakout_preset) faces the same-level bare build. The reference subject is a
        # bare build that spends the same legal budget as a sample; the old all-unspent bare arm stays as a baseline.
        value = core.validate_manifest(core.read_json(ROOT / "Scripts" / "BuildEvaluationManifests" / "p3-breakout-samples.json"))
        arms = {arm["id"]: arm["plan"] for arm in value["design"]["arms"]}
        reference = arms.pop(value["design"]["reference"])
        self.assertEqual(value["design"]["reference"], "bare_spent")
        self.assertEqual(lockdown.requirements(value["scenario"], reference, self.caps)["problems"], [])
        self.assertFalse(reference["subject"].get("keep_points_unspent", False), "the reference spends its points")
        self.assertNotIn("breakout_preset", reference["subject"])
        unspent = arms.pop("bare")
        self.assertTrue(unspent["subject"].get("keep_points_unspent"))
        self.assertEqual(unspent["opponent"], reference["opponent"])
        self.assertEqual(len(arms), 10)
        for arm, plan in arms.items():
            with self.subTest(arm=arm):
                self.assertEqual(lockdown.requirements(value["scenario"], plan, self.caps)["problems"], [])
                self.assertEqual(plan["subject"].get("breakout_preset"), f"breakout_{arm}")
                self.assertEqual(plan["opponent"], reference["opponent"], "every sample faces the same-level bare build")

    def test_breakout_sample_is_judged_by_its_committed_preset(self):
        # A breakout side is proven by the authority's one LD_DEV_BREAKOUT_PRESET and its terminal level and cards; its
        # ordinary deliveries are not evidence.
        plan = {"subject": {"breakout_preset": "breakout_lifesteal"}, "opponent": {}}
        ids = {"subject": "A" * 32, "opponent": "B" * 32}
        rows = {"subject": {"level": 16, "cards": [{}] * 5, "actives": []},
                "opponent": {"level": 16, "cards": [], "actives": [{"id": DEFAULTS["Q"], "slot": "Q"}]}}
        applied = ("LD_DEV_BREAKOUT_PRESET", {"contender": ids["subject"], "preset": "breakout_lifesteal", "level": "16", "cards": "5"}, 0)
        self.assertEqual(lockdown.breakout_roles(plan), {"subject"})
        self.assertEqual(lockdown.breakout_problems([applied], ids, plan, rows), [])
        self.assertEqual(lockdown.delivery_problems(ids, plan, rows, self.caps), [], "a sample's skills are its own")
        self.assertTrue(lockdown.breakout_problems([], ids, plan, rows))
        self.assertTrue(lockdown.breakout_problems([applied, applied], ids, plan, rows))
        rows["subject"]["level"] = 15
        self.assertTrue(lockdown.breakout_problems([applied], ids, plan, rows))
        other = ("LD_DEV_BREAKOUT_PRESET", {"contender": ids["opponent"], "preset": "breakout_lifesteal", "level": "16", "cards": "5"}, 0)
        rows["subject"]["level"] = 16
        self.assertTrue(lockdown.breakout_problems([applied, other], ids, plan, rows))
        # An extra card counts against the sample.
        rows["subject"]["cards"] = [{}] * 6
        self.assertTrue(lockdown.breakout_problems([applied], ids, plan, rows))

    def test_known_illegal_plans_are_refused_before_any_run(self):
        def deliver(row, slot, at="opening_rest"):
            return {"step": "deliver", "at": at, "delivery": row, "slot": slot}

        points = [{"step": "allocate_points", "at": "opening_rest", "points": {"stat_strength": 3}},
                  {"step": "allocate_points", "at": "field", "points": {"stat_physique": 21}}]
        variants = {
            "craft_w_ground is not a crafted delivery of slot Q": [deliver("craft_w_ground", "Q"), *points],
            "stat_strength is not a crafted delivery of slot Q": [deliver("stat_strength", "Q"), *points],
            "slot W is not unlocked: the opening rest opens only Q": [deliver("craft_w_self", "W", "opening_rest"), *points],
            "slot Q already holds craft_q_ground": [deliver("craft_q_ground", "Q", "opening_rest"),
                                                    deliver("craft_q_ground", "Q", "opening_rest"), *points],
        }
        for expected, steps in variants.items():
            with self.subTest(expected=expected):
                problems = self.requirements({"build": steps})["problems"]
                self.assertTrue(any(expected in item and item.startswith("IllegalDecision") for item in problems), problems)
        locked = self.requirements({"build": [{"step": "allocate_points", "at": "opening_rest", "points": {"stat_strength": 3}},
                                              deliver("craft_e_self", "E"),
                                              {"step": "allocate_points", "at": "field", "points": {"stat_physique": 3}}]},
                                   supply=215)["problems"]
        self.assertTrue(any("slot E is not unlocked: the opening rest opens only Q" in item for item in locked), locked)
        # W and E open in the rests R1 and R2, never by level, and a living field body changes no delivery.
        problems = self.requirements({"build": [points[0], deliver("craft_q_ground", "Q", "field"), points[1]]})["problems"]
        self.assertTrue(any("deliveries change only in a rest (FieldBuild)" in item for item in problems), problems)
        for retired in ({"choices": ["ai_select"]}, {"opening_preset": []}, {"presets": [["craft_q_ground"]]}, {"rerolls": 1}):
            with self.subTest(plan=retired), self.assertRaises(ValueError):
                self.requirements(retired)

    def test_unplannable_decisions_are_unsupported_with_their_reason(self):
        plans = {
            "forget_active": {"build": [{"step": "forget", "at": "opening_rest", "slot": "Q"}]},
            "pick_card": {"build": [{"step": "pick_card", "at": "field"}]},
        }
        for decision, subject in plans.items():
            with self.subTest(decision=decision):
                problems = self.requirements(subject)["problems"]
                self.assertTrue(any(item.startswith(f"UnsupportedDecision: {decision} (") for item in problems), problems)
                cases, native_written = self.plan_cases(subject)
                self.assertTrue(all(case["status"] == "Unsupported" for case in cases))
                reasons = {case["arm"]: case["reason"] for case in cases}
                self.assertIn(f"UnsupportedDecision: {decision}", reasons["t"])
                self.assertIn(lockdown.UNPLANNABLE[next(key for key, row in lockdown.UNPLANNABLE.items() if row[0] == decision)][1],
                              reasons["t"], "the refusal states its reason")
                self.assertIn("DesignIncomplete", reasons["ref"])
                self.assertFalse(native_written, "an unsupported decision is never mapped onto a runnable plan")
        for retired in ({"points": {"stat_strength": 2}},
                        {"learn": [{"definition": "craft_q_ground", "slot": "E"}]},
                        {"build": [{"step": "reroll", "at": "field"}]},
                        {"build": [{"step": "opening_base", "at": "opening_rest"}]},
                        {"build": [{"step": "learn", "at": "field", "blueprint": "craft_q_ground", "slot": "Q"}]},
                        {"level_components": list(LEVEL8_CARDS)}):
            with self.subTest(plan=retired), self.assertRaises(ValueError):
                self.requirements(retired)

    def test_a_workshop_plan_is_admitted_with_its_decisions_and_mechanics(self):
        needs = self.requirements(WORKSHOP)
        self.assertEqual(needs["problems"], [])
        self.assertTrue({"set_delivery", "allocate_points", "uninstall_card", "install_card", "preset_level_cards"}
                        <= set(needs["decisions"]))
        self.assertTrue({"build_blaze", "card_live_wire", "stat_strength", "stat_physique", "craft_q_ground"}
                        <= set(needs["mechanics"]))
        cases, native_written = self.plan_cases(WORKSHOP, sample="diagnostic")
        self.assertEqual({case["status"] for case in cases}, {"NotRun"})
        self.assertTrue(native_written)
        cases, _ = self.plan_cases({**WORKSHOP, "build": [{"step": "install", "at": "opening_rest", "card": "card_unknown",
                                                            "target": "body"}, *WORKSHOP["build"]]}, sample="diagnostic")
        self.assertIn("UnsupportedMechanic: card_unknown is not in the adapter's runtime catalog",
                      {case["arm"]: case["reason"] for case in cases}["t"])

    def test_level_cards_are_diagnostic_and_one_per_offer_level(self):
        subject = {"level_cards": list(LEVEL8_CARDS)}
        needs = self.requirements(subject)
        self.assertEqual(needs["problems"], [])
        self.assertIn("preset_level_cards", needs["decisions"])
        cases, native_written = self.plan_cases(subject, sample="diagnostic")
        self.assertEqual({case["status"] for case in cases}, {"NotRun"})
        self.assertTrue(native_written)
        cases, _ = self.plan_cases(subject, sample="legal_search")
        self.assertTrue(all(case["status"] == "Unsupported" for case in cases))
        self.assertIn("diagnostic", {case["arm"]: case["reason"] for case in cases}["t"])
        for invalid, reason in ((list(LEVEL8_CARDS[:-1]), "needs 4 cards"), ([*LEVEL8_CARDS[:-1], "craft_q_ground"], "not a card")):
            with self.subTest(cards=invalid):
                problems = self.requirements({**subject, "level_cards": invalid})["problems"]
                self.assertTrue(any(reason in item for item in problems), problems)
        with self.assertRaisesRegex(ValueError, "card ids"):
            self.requirements({**subject, "level_cards": ["Card-Punch"] * 2})

    def test_workshop_plans_duel_site_cannot_carry_out_are_illegal(self):
        build = WORKSHOP["build"]

        def plan(steps, cards=None):
            return {"level_cards": list(cards or LEVEL8_CARDS), "build": steps}

        deliver, opening, blaze, off, wire, points = build[0], build[1], build[2], build[3], build[4], build[6]
        field_cards = [deliver, opening, *[{**step, "at": "field"} for step in build[2:]]]
        self.assertEqual(self.requirements(plan(field_cards))["problems"], [])
        variants = {
            "allocates 17 of the 24 points": plan([*build[:6], {**points, "points": {"stat_physique": 14}}]),
            "the supply earns 24": plan([*build[:6], {**points, "points": {"stat_physique": 22}}]),
            "deliveries change only in a rest (FieldBuild)": plan([{**deliver, "at": "field"}, *build[1:]]),
            "no stored copy of build_frost": plan([*build[:5], {"step": "install", "at": "opening_rest", "card": "build_frost",
                                                                 "target": "craft_q_ground"}, points]),
            "no stored copy of build_blaze": plan([*build[:6], blaze, points]),
            "a body card goes on the body": plan([*build[:4], {**wire, "target": "dash"}, *build[5:]]),
            "a build card names a crafted skill, not body": plan([deliver, opening, {**blaze, "target": "body"}, *build[3:]]),
            "cannot prove craft_q_directional is held here": plan([deliver, opening, {**blaze, "target": "craft_q_directional"},
                                                                    *build[3:]]),
            "chooses one of": plan([*build[:4], {"step": "install", "at": "opening_rest", "card": "card_live_wire", "target": "body"},
                                    *build[5:]]),
            "takes no element": plan([deliver, opening, {**blaze, "element": "fire"}, *build[3:]]),
            "no copy of card_live_wire is installed": plan([*build[:3], {"step": "uninstall", "at": "opening_rest",
                                                                          "card": "card_live_wire"}, *build[4:]]),
            "no point is allocated by an earlier step": plan([deliver, {"step": "respec", "at": "opening_rest"}, *build[1:]]),
            "a rest-window command": plan([*build[:6], {"step": "respec", "at": "field"}, points]),
            "the opening rest comes before the field": plan([deliver, points, opening, *build[2:6]]),
        }
        for expected, subject in variants.items():
            with self.subTest(expected=expected):
                problems = self.requirements(subject)["problems"]
                self.assertTrue(any(expected in item and item.startswith("IllegalDecision") for item in problems), problems)

    def test_a_displace_card_needs_a_pushing_host(self):
        # Review1-A: 补一脚 (requires displace) on a host without a push is refused before the run (it used to end every Case
        # Invalid); a push installed on that host first lets it on.
        build = WORKSHOP["build"]
        cards = ["build_juggle", "build_heavy", "card_third_breath", "card_hang_on"]
        deliver, opening, points = build[0], build[1], build[6]
        juggle = {"step": "install", "at": "opening_rest", "card": "build_juggle", "target": "craft_q_ground"}
        heavy = {**juggle, "card": "build_heavy"}
        alone = self.requirements({"level_cards": cards, "build": [deliver, opening, juggle, points]})["problems"]
        self.assertTrue(any("requires a host that displaces" in item and item.startswith("IllegalDecision") for item in alone), alone)
        hosted = self.requirements({"level_cards": cards, "build": [deliver, opening, heavy, juggle, points]})["problems"]
        self.assertFalse(any("displaces" in item for item in hosted), hosted)
        removed = self.requirements({"level_cards": cards, "build": [deliver, opening, heavy,
                                                                    {"step": "uninstall", "at": "opening_rest", "card": "build_heavy"},
                                                                    juggle, points]})["problems"]
        self.assertTrue(any("requires a host that displaces" in item for item in removed), removed)

    def test_a_delivery_change_moves_the_cards_its_new_delivery_carries(self):
        # PR #487 review: ApplySetDelivery moves 重击 from craft_q_ground to craft_q_directional, so 补一脚 (requires displace)
        # finds its push on the new host.
        build = WORKSHOP["build"]
        cards = ["build_heavy", "build_juggle", "card_third_breath", "card_hang_on"]
        deliver, opening, points = build[0], build[1], build[6]
        steps = [deliver, opening, {"step": "install", "at": "opening_rest", "card": "build_heavy", "target": "craft_q_ground"},
                 {"step": "deliver", "at": "opening_rest", "delivery": "craft_q_directional", "slot": "Q"},
                 {"step": "install", "at": "opening_rest", "card": "build_juggle", "target": "craft_q_directional"}, points]
        self.assertEqual(self.requirements({"level_cards": cards, "build": steps})["problems"], [])
        self.assertEqual(lockdown.planned_cards(steps, self.caps, cards),
                         {("build_heavy", "Skill", "craft_q_directional", "None"): 1,
                          ("build_juggle", "Skill", "craft_q_directional", "None"): 1})
        stale = [*steps[:4], {**steps[4], "target": "craft_q_ground"}, points]
        problems = self.requirements({"level_cards": cards, "build": stale})["problems"]
        self.assertTrue(any("cannot prove craft_q_ground is held here" in item for item in problems), problems)

    def test_a_delivery_change_reclaims_the_cards_its_new_delivery_cannot_carry(self):
        # 天女散花 fans a flight or a throw, never a locked hit: the targeted delivery sends it back to the library, 重击 moves.
        build = WORKSHOP["build"]
        cards = ["build_fan_shot", "build_heavy", "card_third_breath", "card_hang_on"]
        deliver, opening, points = build[0], build[1], build[6]
        fan = {"step": "install", "at": "opening_rest", "card": "build_fan_shot", "target": "craft_q_ground"}
        steps = [deliver, opening, fan, {**fan, "card": "build_heavy"},
                 {"step": "deliver", "at": "opening_rest", "delivery": "craft_q_targeted", "slot": "Q"}, points]
        self.assertEqual(self.requirements({"level_cards": cards, "build": steps})["problems"], [])
        self.assertEqual(lockdown.planned_cards(steps, self.caps, cards), {("build_heavy", "Skill", "craft_q_targeted", "None"): 1})
        for expected, step in {"cannot carry build_fan_shot": {**fan, "target": "craft_q_targeted"},
                               "no copy of build_fan_shot is installed": {"step": "uninstall", "at": "opening_rest",
                                                                          "card": "build_fan_shot"}}.items():
            with self.subTest(expected=expected):
                problems = self.requirements({"level_cards": cards, "build": [*steps[:5], step, points]})["problems"]
                self.assertTrue(any(expected in item and item.startswith("IllegalDecision") for item in problems), problems)

    def test_a_delivery_change_past_the_bar_keeps_every_moved_card(self):
        # craft_q_ground costs 20 and craft_q_targeted 24: 80 of cards fill the ground bar and overflow the targeted one.
        # Product decision 2026-12: a cost past the bar folds into cooldown, so every moved card stays (泼水 included).
        cards = ["build_heavy"] * 6 + ["card_encore", "build_soak"]
        params = self.caps["scenarios"]["duel_site"]["parameters"]
        supply = lockdown.cumulative_xp({"xp_to_next": params["xp_to_next"]})[-1]
        earned = params["opening_points"] + params["points_per_level"] * (lockdown.level_for({"xp_to_next": params["xp_to_next"]}, supply) - 1)
        on_ground = [{"step": "install", "at": "opening_rest", "card": card, "target": "craft_q_ground"}
                     for card in ("build_soak", "card_encore", *["build_heavy"] * 6)]
        steps = [WORKSHOP["build"][0], *on_ground, {"step": "deliver", "at": "opening_rest", "delivery": "craft_q_targeted", "slot": "Q"},
                 {"step": "allocate_points", "at": "opening_rest", "points": {"stat_physique": earned}}]
        self.assertEqual(self.requirements({"level_cards": cards, "build": steps}, supply=supply)["problems"], [])
        self.assertEqual(lockdown.planned_cards(steps, self.caps, cards),
                         {("build_heavy", "Skill", "craft_q_targeted", "None"): 6, ("card_encore", "Skill", "craft_q_targeted", "None"): 1,
                          ("build_soak", "Skill", "craft_q_targeted", "None"): 1})
        # A ninth card past the bar installs as well: nothing is refused for its cost.
        more = ["build_heavy"] * 7 + ["card_encore", "build_soak"]
        extra = [*steps[:-1], {"step": "install", "at": "opening_rest", "card": "build_heavy", "target": "craft_q_targeted"}, steps[-1]]
        problems = self.requirements({"level_cards": more, "build": extra}, supply=supply)["problems"]
        self.assertFalse(any("momentum bar" in item for item in problems), problems)

    def test_rapid_fire_shares_a_skill_with_a_repeat_or_a_fan(self):
        # Product decision 2026-12: 连珠炮 goes beside 再来一遍 and 天女散花 in either order, and copies of a card that once held
        # a single-copy key (血契, 梭哈) stack; the plan raises no problem for them.
        build = WORKSHOP["build"]
        deliver, opening, points = build[0], build[1], build[6]

        def install(card):
            return {"step": "install", "at": "opening_rest", "card": card, "target": "craft_q_ground"}

        for first, second in (("card_encore", "build_rapid_fire"), ("build_rapid_fire", "card_encore"),
                              ("build_fan_shot", "build_rapid_fire"), ("build_rapid_fire", "build_fan_shot"),
                              ("build_blood_pact", "build_all_in"), ("build_blood_pact", "build_blood_pact")):
            with self.subTest(first=first, second=second):
                cards = [first, second, "card_third_breath", "card_hang_on"]
                self.assertEqual(self.requirements({"level_cards": cards,
                                                    "build": [deliver, opening, install(first), install(second), points]})["problems"], [])
        self.assertNotIn("exclusive", self.caps["mechanics"]["build_blood_pact"])
        cards = ["card_encore", "build_fan_shot", "card_encore", "card_hang_on"]
        self.assertEqual(self.requirements({"level_cards": cards, "build": [deliver, opening, install("card_encore"),
                                                                          install("build_fan_shot"), install("card_encore"),
                                                                          points]})["problems"], [])

    def test_workshop_step_shapes_are_strict(self):
        base = {"step": "install", "at": "opening_rest", "card": "build_blaze", "target": "craft_q_ground"}
        shapes = (
            {**base, "slot": "Q"}, {**base, "at": "rest_1"}, {**base, "card": "Build-Blaze"}, {**base, "target": "Wing-Slot"},
            {**base, "target": {"kind": "delivery", "id": "craft_q_ground"}}, {**base, "element": "ice"},
            {"step": "install", "at": "opening_rest", "card": "build_blaze"},
            {"step": "uninstall", "at": "opening_rest", "card": "build_blaze", "target": "body"},
            {"step": "allocate_points", "at": "field", "points": {"stat_strength": 0}},
            {"step": "allocate_points", "at": "field", "points": {"stat_strength": True}},
            {"step": "allocate_points", "at": "field", "points": {}},
            {"step": "deliver", "at": "field", "delivery": "craft_q_ground", "slot": "R"},
            {"step": "deliver", "at": "field", "delivery": "craft_q_ground"},
            {"step": "deliver", "at": "field", "delivery": "Craft-Q", "slot": "Q"},
        )
        for shape in shapes:
            with self.subTest(step=shape), self.assertRaises(ValueError):
                self.requirements({**WORKSHOP, "build": [shape]})
        with self.assertRaisesRegex(ValueError, "at most 32 steps"):
            self.requirements({**WORKSHOP, "build": [{"step": "respec", "at": "opening_rest"}] * (lockdown.NATIVE_MAX_BUILD_STEPS + 1)})
        header = (ROOT / "Source/Lockdown/Public/Probes/LDBuildEvaluationProbe.h").read_text(encoding="utf-8")
        self.assertIn(f"inline constexpr int32 MaxBuildSteps = {lockdown.NATIVE_MAX_BUILD_STEPS};", header)

    def test_a_bare_build_may_keep_every_earned_point_unspent_only_when_it_says_so(self):
        # 0 XP stays at level 1: Q and the 3 opening points. One point in and back out leaves all unspent.
        bare = {"keep_points_unspent": True,
                "build": [{"step": "allocate_points", "at": "opening_rest", "points": {"stat_strength": 1}},
                          {"step": "respec", "at": "opening_rest"}]}
        needs = self.requirements(bare, supply=0)
        self.assertEqual(needs["problems"], [])
        self.assertIn("respec_points", needs["decisions"])
        unsaid = {key: value for key, value in bare.items() if key != "keep_points_unspent"}
        self.assertTrue(any("allocates 0 of the 3 points its supply earns" in item
                            for item in self.requirements(unsaid, supply=0)["problems"]))
        kept = {**bare, "build": bare["build"][:1]}
        self.assertTrue(any("leaves 1 points allocated; keep_points_unspent keeps all 3 earned points unspent" in item
                            for item in self.requirements(kept, supply=0)["problems"]))
        self.assertTrue(any("keep_points_unspent needs a planned build" in item
                            for item in self.requirements({"keep_points_unspent": True},
                                                          supply=0)["problems"]))
        with self.assertRaisesRegex(ValueError, "keep_points_unspent: true or false"):
            self.requirements({**bare, "keep_points_unspent": "yes"}, supply=0)

    def test_an_uncatalogued_candidate_is_unsupported_end_to_end(self):
        for definition in ("craft_q_beam", "attr_protein", "opening_athlete"):
            subject = {"build": [{"step": "deliver", "at": "field", "delivery": definition, "slot": "Q"},
                                 {"step": "allocate_points", "at": "opening_rest", "points": {"stat_strength": 3}},
                                 {"step": "allocate_points", "at": "field", "points": {"stat_physique": 21}}]}
            with self.subTest(definition=definition), tempfile.TemporaryDirectory() as temp:
                path = Path(temp) / "m.json"
                path.write_text(json.dumps(manifest(subject=subject)), encoding="utf-8")
                code = core.main(["plan", "--manifest", str(path), "--run-dir", str(Path(temp) / "run"), "--project-root", str(ROOT)])
                cases = core.read_cases(Path(temp) / "run")
                self.assertEqual(code, 3)
                reasons = {case["arm"]: case["reason"] for case in cases}
                self.assertIn(f"UnsupportedMechanic: {definition} is not in the adapter's runtime catalog", reasons["t"])
                self.assertTrue(all(case["status"] == "Unsupported" for case in cases))

    def test_native_input_swaps_sides_and_keeps_exact_seeds(self):
        value = manifest(subject={}, sample="diagnostic")
        value["resolved"] = {}
        cases = [{"case_id": "c000a-t", "seed": "18446744073709551615", "arm": "t", "side": 0},
                 {"case_id": "c000b-t", "seed": "18446744073709551615", "arm": "t", "side": 1}]
        native = lockdown.native_input("run-1", value, self.caps, cases)
        self.assertEqual((native["schema"], native["schema_version"], native["content_root"]),
                         (lockdown.NATIVE_INPUT_SCHEMA, 7, self.caps["content"]["digest"]))
        first, second = native["cases"]
        self.assertEqual(set(first), {"case_id", "seed", "site", "duel_timeout_ms", "wall_timeout_s", "contenders"})
        self.assertEqual(first["seed"], "18446744073709551615")
        self.assertEqual([(row["role"], row["slot"]) for row in first["contenders"]], [("subject", 0), ("opponent", 1)])
        self.assertEqual([(row["role"], row["slot"]) for row in second["contenders"]], [("subject", 1), ("opponent", 0)])
        subject, opponent = first["contenders"]
        self.assertEqual(set(subject), {"role", "slot", "supply_xp", "level_cards", "build"},
                         "the native contender keys")
        self.assertEqual(subject["supply_xp"], SUPPLY)
        self.assertEqual(subject["level_cards"], [])
        self.assertEqual(opponent["build"], [])
        self.assertEqual(subject["build"], [], "without a build list the production rule builds")
        self.assertEqual(first["wall_timeout_s"], 120)
        workshop = manifest(subject=WORKSHOP)
        native = lockdown.native_input("run-2", workshop, self.caps, cases[:1])
        self.assertEqual(native["cases"][0]["contenders"][0]["build"], WORKSHOP["build"],
                         "the planned steps reach the native driver unchanged and in order")

    def test_kite_stance_reaches_native_only_when_planned(self):
        kite = {"stance": {"kind": "kite", "standoff_cm": 600}}
        case = [{"case_id": "c000a-t", "seed": "7", "arm": "t", "side": 0}]
        native = lockdown.native_input("run-1", manifest(subject=kite, sample="diagnostic"), self.caps, case)
        subject, opponent = native["cases"][0]["contenders"]
        self.assertEqual(subject["stance"], {"kind": "kite", "standoff_cm": 600})
        self.assertNotIn("stance", opponent, "pursue is spelled by omission so old inputs stay byte-identical")
        for invalid in ({"kind": "pursue", "standoff_cm": 600}, {"kind": "kite", "standoff_cm": 100},
                        {"kind": "kite", "standoff_cm": 2001}, {"kind": "kite"}, {"kind": "kite", "standoff_cm": True},
                        {"kind": "kite", "standoff_cm": 600, "extra": 1},
                        {"kind": "guard", "standoff_cm": 600}, {"kind": "kite", "standoff_cm": 600, "threshold_bp": 3000},
                        {"kind": "guard", "standoff_cm": 600, "threshold_bp": 9001},
                        {"kind": "hold", "standoff_cm": 600, "leash_cm": 499}):
            with self.subTest(stance=invalid), self.assertRaises(ValueError):
                lockdown.native_input("run-1", manifest(subject={**kite, "stance": invalid}, sample="diagnostic"),
                                      self.caps, case)
        for valid in ({"kind": "burst", "standoff_cm": 700, "leash_cm": 1200}, {"kind": "hold", "standoff_cm": 600},
                      {"kind": "guard", "standoff_cm": 600, "threshold_bp": 3500}, {"kind": "strafe", "standoff_cm": 500}):
            with self.subTest(stance=valid):
                native = lockdown.native_input("run-1", manifest(subject={**kite, "stance": valid}, sample="diagnostic"),
                                               self.caps, case)
                self.assertEqual(native["cases"][0]["contenders"][0]["stance"], valid)

    def test_operation_knobs_reach_native_with_any_stance(self):
        case = [{"case_id": "c000a-t", "seed": "7", "arm": "t", "side": 0}]
        for valid in ({"kind": "kite", "standoff_cm": 450, "reaction_ms": 800, "aim_error_cm": 200, "skip_bp": 3500},
                      {"kind": "pursue", "reaction_ms": 150}, {"kind": "pursue", "aim_error_cm": 0},
                      {"kind": "guard", "standoff_cm": 600, "threshold_bp": 3500, "skip_bp": 9000, "reaction_ms": 1500,
                       "aim_error_cm": 400},
                      {"kind": "pursue", "warning_react_ms": 250}, {"kind": "pursue", "warning_react_ms": 450, "lead_aim": True},
                      {"kind": "burst", "standoff_cm": 420, "warning_react_ms": 0, "reserve_dash": True},
                      {"kind": "kite", "standoff_cm": 450, "lead_aim": False}):
            with self.subTest(stance=valid):
                plan = manifest(subject={"stance": valid}, sample="diagnostic")
                native = lockdown.native_input("run-1", plan, self.caps, case)
                self.assertEqual(native["cases"][0]["contenders"][0]["stance"], valid)
        for invalid in ({"kind": "kite", "standoff_cm": 450, "reaction_ms": 1501},
                        {"kind": "kite", "standoff_cm": 450, "aim_error_cm": -1},
                        {"kind": "kite", "standoff_cm": 450, "skip_bp": 9001},
                        {"kind": "kite", "standoff_cm": 450, "skip_bp": True},
                        {"kind": "kite", "standoff_cm": 450, "reaction_ms": 800.0},
                        {"kind": "pursue"}, {"kind": "pursue", "reaction_ms": 150, "standoff_cm": 600},
                        {"kind": "pursue", "reaction_ms": 150, "leash_cm": 600},
                        {"kind": "pursue", "warning_react_ms": 1501}, {"kind": "pursue", "warning_react_ms": -1},
                        {"kind": "pursue", "lead_aim": 1}, {"kind": "pursue", "lead_aim": "true"}):
            with self.subTest(stance=invalid), self.assertRaises(ValueError):
                plan = manifest(subject={"stance": invalid}, sample="diagnostic")
                lockdown.native_input("run-1", plan, self.caps, case)


class EvidenceTest(AdapterCase):
    def test_operation_knobs_are_facts_and_must_reach_the_native_profile(self):
        stance = {"kind": "kite", "standoff_cm": 450, "reaction_ms": 800, "aim_error_cm": 200, "skip_bp": 3500}
        plan = manifest(subject={"stance": stance}, sample="diagnostic")
        begin = f"LD_EVAL_CASE_BEGIN case=c000a-t index=0 seed=7 subject={S} opponent={O}"
        line = (f"LD_EVAL_PROFILE contender={S} rival={O} site=capture "
                f"reaction_ms=800 aim_error_cm=200 skip_bp=3500")
        text = trace().replace(begin, begin + "\n" + line)
        out = self.evidence(text=text, plan_manifest=plan)
        self.assertEqual(out["status"], "Completed", out["reason"])
        exact = {"reaction_ms": 0, "aim_error_cm": 0, "skip_bp": 0, "warning_react_ms": -1, "lead_aim": False,
                 "reserve_dash": False}
        self.assertEqual(out["facts"]["operation"], {
            "subject": {**exact, "reaction_ms": 800, "aim_error_cm": 200, "skip_bp": 3500}, "opponent": exact},
            "a knob left at its default may be absent from the profile line")
        for invalid in (trace(), text.replace("skip_bp=3500", "skip_bp=0"), text.replace(line, line + "\n" + line)):
            with self.subTest(text=invalid[:0]):
                out = self.evidence(text=invalid, plan_manifest=plan)
                self.assertEqual(out["status"], "Invalid")
                self.assertIn("Setup: the subject operation knobs did not reach the native profile", out["reason"])
        self.assertEqual(self.evidence()["facts"]["operation"]["subject"], exact, "no knobs is exact play")
        # B01 S3B-08: the warning reaction and lead aim must reach the native profile like the other knobs.
        stance = {"kind": "pursue", "warning_react_ms": 250, "lead_aim": True}
        plan = manifest(subject={"stance": stance}, sample="diagnostic")
        line = (f"LD_EVAL_PROFILE contender={S} rival={O} site=capture "
                f"reaction_ms=0 aim_error_cm=0 skip_bp=0 warning_react_ms=250 lead_aim=1")
        text = trace().replace(begin, begin + "\n" + line)
        out = self.evidence(text=text, plan_manifest=plan)
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertEqual(out["facts"]["operation"]["subject"], {**exact, "warning_react_ms": 250, "lead_aim": True})
        for invalid in (text.replace("warning_react_ms=250", "warning_react_ms=-1"), text.replace("lead_aim=1", "lead_aim=0")):
            with self.subTest(text=invalid[-40:]):
                self.assertEqual(self.evidence(text=invalid, plan_manifest=plan)["status"], "Invalid")

    def test_actual_field_spawn_is_not_the_first_opening_rest_heartbeat(self):
        rest = heartbeat(100, S, "6900,-500,2") + "\n" + heartbeat(100, O, "7300,-500,2")
        field = "LD_FIELD_ENTER generation=2 segment=0 at_ms=5000 field_t_ms=0 final=0"
        spawn = (f"LD_EVAL_FIELD_SPAWN t=5000 generation=2 contender={S} life=2 pos=-4400,2400,102\n"
                 f"LD_EVAL_FIELD_SPAWN t=5000 generation=2 contender={O} life=2 pos=-2400,4400,102")
        text = trace(drop=("s_spawn", "o_spawn")).replace(field, rest + "\n" + field + "\n" + spawn)
        out = self.evidence(text=text)
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertEqual(out["facts"]["spawn"], {"subject": "-4400,2400,102", "opponent": "-2400,4400,102"})
        for invalid in (text.replace(spawn.splitlines()[0] + "\n", ""),
                        text.replace("life=2 pos=-4400", "life=0 pos=-4400"),
                        text.replace("t=5000 generation=2 contender=" + S, "t=4999 generation=2 contender=" + S)):
            self.assertIn("field spawn", self.evidence(text=invalid)["reason"].lower())

    def test_level_cards_require_ordered_staging_grants_and_the_terminal_cards(self):
        subject = {"level_cards": list(LEVEL8_CARDS)}
        plan = manifest(subject=subject, sample="diagnostic")
        value = result()
        value["contenders"][0]["cards"] = [card(name, serial) for serial, name in enumerate(LEVEL8_CARDS, 1)]
        joined = ",".join(LEVEL8_CARDS)
        stage = f"LD_EVAL_CARD_PRESET t=55 contender={S} ticket=1 cards={joined}"
        old_grant = f"LD_LEVEL_UP t=60 contender={S} level=1->8 choices_earned=2 unspent_points=5"
        grant = old_grant + " card_offers=0"
        text = trace().replace(REWARD_LINE, stage + "\n" + REWARD_LINE).replace(old_grant, grant)
        out = self.evidence(value, text, plan)
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertEqual(out["facts"]["card_presets"]["subject"][0]["cards"], joined)
        variants = [
            text.replace(stage + "\n", ""),
            text.replace(stage, stage + "\n" + stage),
            text.replace(stage + "\n", "").replace(grant, grant + "\n" + stage),
            text.replace("t=55 contender=" + S, "t=6000 contender=" + S),
            text.replace(grant, old_grant + " card_offers=7"),
            text.replace(stage, stage.replace(joined, ",".join(reversed(LEVEL8_CARDS)))),
        ]
        for invalid in variants:
            with self.subTest(trace=invalid):
                self.assertIn("PresetNotApplied", self.evidence(value, invalid, plan)["reason"])
        altered = copy.deepcopy(value)
        altered["contenders"][0]["cards"].pop()
        self.assertIn("the level cards are", self.evidence(altered, text, plan)["reason"])
        self.assertIn("unplanned level-card", self.evidence(text=trace(stage))["reason"])

    def test_first_field_is_duel_clock_origin_after_opening_rest(self):
        out = self.evidence(text=trace())
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertEqual(out["metrics"]["decision_time_ms"], {"value": 15000, "censored": False})

    def test_match_start_cannot_be_substituted_for_field_start(self):
        value = result(started_at_ms=0)
        value["outcome"]["t_ms"] = 20000
        out = self.evidence(value, trace())
        self.assertEqual(out["status"], "Invalid", out)
        self.assertIn("field", out["reason"].lower())

    def test_field_start_must_be_unique_and_match_generation_and_time(self):
        field = "LD_FIELD_ENTER generation=2 segment=0 at_ms=5000 field_t_ms=0 final=0"
        for text in (trace(drop=("field",)), trace(field),
                     trace().replace(field, field.replace("generation=2", "generation=3")),
                     trace().replace(field, field.replace("at_ms=5000", "at_ms=5001")),
                     trace().replace(field, field.replace("field_t_ms=0", "field_t_ms=1")),
                     trace().replace("LD_MATCH_STARTED generation=2", "LD_MATCH_STARTED generation=3")):
            with self.subTest(text=text):
                out = self.evidence(text=text)
                self.assertEqual(out["status"], "Invalid", out)
                self.assertIn("TraceIncomplete", out["reason"])

    def test_timeout_receipt_must_match_the_planned_horizon(self):
        value = result(kind="timeout", ended_at_ms=50000)
        value["contenders"][1] = contender("opponent", 1, O, hp=10000)
        value["outcome"]["t_ms"] = 0
        out = self.evidence(value, trace(drop=("lethal", "death", "death_reward")))
        self.assertEqual(out["status"], "Invalid", out)
        self.assertIn("horizon", out["reason"])

    def test_a_decided_duel_measures_only_committed_hits_up_to_the_outcome(self):
        out = self.evidence(text=trace(hit(21000, S, O, "9.00", "0.00", "9.00", "0.00", "0.00")))
        self.assertEqual(out["status"], "Completed", out["reason"])
        metrics = out["metrics"]
        self.assertEqual(metrics["duel_score"], {"value": 1, "censored": False})
        self.assertEqual(metrics["damage_dealt_hp"]["value"], 620.0)
        self.assertEqual(metrics["damage_taken_hp"]["value"], 40.0)
        self.assertEqual(metrics["subject_hp_end_bp"]["value"], 5000)
        self.assertEqual(metrics["decision_time_ms"], {"value": 15000, "censored": False})
        facts = out["facts"]
        self.assertEqual([(step["kind"], step["card"], step["slot"], step["points"]) for step in facts["build_steps"]["opponent"]],
                         [("SetDelivery", DEFAULTS["Q"], "Q", "-"), ("SetDelivery", DEFAULTS["W"], "W", "-"),
                          ("SetDelivery", DEFAULTS["E"], "E", "-"), ("AllocatePoints", "-", "-", "1,2,0,2,0")])
        self.assertEqual(facts["builds"]["subject"]["actives"], [f"{DEFAULTS[slot]}/{slot}" for slot in "QWE"])
        self.assertEqual(facts["builds"]["subject"]["stat_points"]["stat_strength"], 2)

    def test_casts_and_time_to_kill_come_from_ld_cast_and_the_first_duelist_hit(self):
        casts = (f"LD_CAST t=4000 contender={S} life=1 casts=1 added=1",  # the opening rest, before the duel clock
                 f"LD_CAST t=9000 contender={S} life=2 casts=2 added=1",
                 f"LD_CAST t=11500 contender={O} life=2 casts=1 added=1",
                 f"LD_CAST t=12000 contender={S} life=2 casts=4 added=2",
                 f"LD_CAST t=20017 contender={O} life=2 casts=2 added=1",  # the outcome's own advance
                 f"LD_CAST t=21000 contender={S} life=2 casts=5 added=1")  # after the outcome
        out = self.evidence(text=trace(*casts, drop=NO_CASTS))
        self.assertEqual(out["status"], "Completed", out["reason"])
        # The first hit between the duelists lands at 10000, the opponent dies at 20000.
        self.assertEqual(out["metrics"]["engage_to_kill_ms"], {"value": 10000, "censored": False})
        self.assertEqual(out["metrics"]["subject_casts"], {"value": 3, "censored": False})
        self.assertEqual(out["metrics"]["opponent_casts"], {"value": 2, "censored": False})
        value = result(kind="timeout", ended_at_ms=50000)
        value["contenders"][1] = contender("opponent", 1, O, hp=10000)
        timeout = self.evidence(value, trace(*casts, drop=("lethal", "death", "death_reward", *NO_CASTS)))
        self.assertEqual(timeout["status"], "Completed", timeout["reason"])
        self.assertEqual(timeout["metrics"]["engage_to_kill_ms"], {"value": 40000, "censored": True})
        skill = hit(12500, S, O, "10.00", "0.00", "10.00", "520.00", "510.00").replace("via=basic class=basic",
                                                                                      "via=learned:craft_q_targeted class=ability")
        self.assertIn("duelist skill hits without any LD_CAST line", self.evidence(text=trace(skill, drop=NO_CASTS))["reason"])
        self.assertEqual(self.evidence(text=trace(skill, *casts, drop=NO_CASTS))["status"], "Completed")
        self.assertIn("LD_CAST has no valid authority time or count",
                      self.evidence(text=trace(f"LD_CAST t=9000 contender={S} life=2 casts=1 added=0"))["reason"])

    def test_auto_empower_is_a_host_switch_counted_per_side(self):
        def empower(t, src, outcome="applied", host="Q", serial=1):
            paid = "0.00" if outcome == "prepaid" else "50.00"
            return (f"LD_EMPOWER t={t} src={src} life=2 host={host} processor=strike source=learned:craft_q_targeted "
                    f"serial={serial if outcome != 'short' else 0} paid={paid} before=70.00 after=20.00 outcome={outcome}")

        on = manifest()
        on["scenario"]["parameters"]["empower"] = True
        # 12000: the Q released at 9000 paid for an empowered basic; its delivery is the same empowerment.
        lines = (empower(9000, S), empower(12000, S, "prepaid", host="Basic", serial=2), empower(13000, S, "short"),
                 empower(14000, O, host="Basic"), empower(4000, S, serial=9))  # 4000: the opening rest, before the duel
        out = self.evidence(text=trace(*lines), plan_manifest=on)
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertEqual((out["metrics"]["subject_empowers"]["value"], out["metrics"]["opponent_empowers"]["value"]), (1, 1))
        self.assertEqual(out["facts"]["empower"]["subject"],
                         {"empowers": 1, "delivered": 1, "short": 1, "paid": 50.0, "hosts": {"Q": 1}, "processors": {"strike": 1}})
        # An off run has no empower line; one is a setup failure, not a result.
        self.assertIn("Setup: an LD_EMPOWER line in a run without auto-empower",
                      self.evidence(text=trace(empower(9000, S)))["reason"])
        self.assertEqual(self.evidence()["metrics"]["subject_empowers"], {"value": 0, "censored": False})
        # The scenario names the Host switches; the run must have been started with exactly those.
        self.assertEqual(lockdown.scenario_problems(on["scenario"], self.caps), [])
        self.assertEqual(lockdown.engine_switches(on), ["-LDEmpower"])
        on["scenario"]["parameters"]["empower_host"] = "D"
        self.assertEqual(lockdown.engine_switches(on), ["-LDEmpower", "-LDEmpowerHost=D"])
        self.assertEqual(lockdown.runner_problems(on, {"engine_switches": ["-LDEmpower", "-LDEmpowerHost=D"]}), [])
        self.assertTrue(lockdown.runner_problems(on, {}))
        self.assertEqual(lockdown.runner_problems(manifest(), {}), [])
        bad = manifest()
        bad["scenario"]["parameters"]["empower_host"] = "Q"
        self.assertTrue(any("empower_host" in problem for problem in lockdown.scenario_problems(bad["scenario"], self.caps)))

    def test_host_experiment_switches_follow_the_empower_switches(self):
        proto = manifest()
        proto["scenario"]["parameters"]["host_switches"] = ["-LDProtoPotDelay=0.45", "-LDProtoAgency", "-LDProtoX2"]
        self.assertEqual(lockdown.scenario_problems(proto["scenario"], self.caps), [], "a switch name may carry digits")
        self.assertEqual(lockdown.engine_switches(proto), ["-LDProtoPotDelay=0.45", "-LDProtoAgency", "-LDProtoX2"])
        self.assertTrue(lockdown.runner_problems(proto, {"engine_switches": ["-LDProtoPotDelay=0.45"]}))
        empowered = manifest()
        empowered["scenario"]["parameters"].update(empower=True, host_switches=["-LDProtoAgency"])
        self.assertEqual(lockdown.engine_switches(empowered), ["-LDEmpower", "-LDProtoAgency"])
        self.assertEqual(lockdown.scenario_problems(empowered["scenario"], self.caps), [])
        for switches in (["-LDEmpowerHost=Q"], ["-LDEmpower"], ["-ExecCmds=quit"], ["-LDProtoX=1 -LDEmpower"], "-LDProtoX",
                         ["-LDProtoX", "-LDProtoX"]):
            bad = manifest()
            bad["scenario"]["parameters"]["host_switches"] = switches
            self.assertTrue(lockdown.scenario_problems(bad["scenario"], self.caps), switches)

    def test_a_planned_empower_host_is_the_sides_accepted_host_command(self):
        on = manifest()
        on["scenario"]["parameters"]["empower"] = True
        for arm in on["design"]["arms"]:
            arm["plan"]["subject"]["empower_host"] = "Q"
        host = f"LD_EMPOWER_HOST t=1000 src={S} host=Q sequence=1"
        profile = f"LD_EVAL_PROFILE contender={S} rival={O} site=capture empower=Q"
        empower = (f"LD_EMPOWER t=9000 src={S} life=2 host=Q processor=strike source=learned:craft_q_targeted serial=1 "
                   "paid=50.00 before=70.00 after=20.00 outcome=applied")
        out = self.evidence(text=trace(profile, host, empower), plan_manifest=on)
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertIn("Setup: the subject native profile has empower=auto, the run needs Q",
                      self.evidence(text=trace(profile.replace("empower=Q", "empower=auto"), host, empower),
                                    plan_manifest=on)["reason"])
        self.assertIn("Setup: the subject native profile has empower=Q, the run needs off",
                      self.evidence(text=trace(profile))["reason"])
        self.assertIn("EmpowerHostNotApplied: the subject host commands are none",
                      self.evidence(text=trace(empower), plan_manifest=on)["reason"])
        self.assertIn("EmpowerHostNotApplied: the subject empowered ['Basic']",
                      self.evidence(text=trace(host, empower.replace("host=Q", "host=Basic")), plan_manifest=on)["reason"])
        with self.assertRaises(ValueError):
            lockdown._side_plan({"subject": {"empower_host": "R"}}, "subject")
        off = manifest()
        for arm in off["design"]["arms"]:
            arm["plan"]["opponent"]["empower_host"] = "D"
        problems = lockdown.requirements(off["scenario"], off["design"]["arms"][0]["plan"], self.caps)["problems"]
        self.assertTrue(any("empower_host needs the scenario's empower true" in problem for problem in problems))

    def test_an_undecided_duel_is_censored_not_lost(self):
        value = result(kind="timeout", ended_at_ms=50000)
        value["contenders"][1] = contender("opponent", 1, O, hp=10000)
        out = self.evidence(value, trace(drop=("lethal", "death", "death_reward")))
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertEqual(out["metrics"]["duel_score"], {"value": 0, "censored": True})
        self.assertEqual(out["metrics"]["decision_time_ms"], {"value": 45000, "censored": True})

    def test_a_timeout_without_any_duelist_hit_is_no_engagement_not_censored(self):
        value = result(kind="timeout", ended_at_ms=50000)
        value["contenders"][1] = contender("opponent", 1, O, hp=10000)
        no_hits = ("hit1", "hit2", "lethal", "death", "death_reward")
        out = self.evidence(value, trace(drop=no_hits))
        self.assertEqual(out["status"], "Invalid", out)
        self.assertIn("NoEngagement", out["reason"])
        self.assertIn("closest approach 200 cm", out["reason"], "the 6000 heartbeats stand 200 cm apart")
        # A kite stance may keep its distance on purpose: the same timeout is a censored result.
        stance = {"kind": "kite", "standoff_cm": 600}
        kite = manifest(subject={"stance": stance}, sample="diagnostic")
        begin = f"LD_EVAL_CASE_BEGIN case=c000a-t index=0 seed=7 subject={S} opponent={O}"
        profile = f"LD_EVAL_PROFILE contender={S} rival={O} site=capture reaction_ms=0 aim_error_cm=0 skip_bp=0"
        kept = self.evidence(value, trace(drop=no_hits).replace(begin, begin + "\n" + profile), plan_manifest=kite)
        self.assertEqual(kept["status"], "Completed", kept["reason"])
        self.assertTrue(kept["metrics"]["duel_score"]["censored"])

    def test_a_duelist_that_never_casts_through_its_engagement_is_invalid(self):
        out = self.evidence(text=trace(drop=("o_cast",)))
        self.assertEqual(out["status"], "Invalid", out)
        self.assertIn("NeverCast: the opponent", out["reason"])
        self.assertNotIn("the subject", out["reason"])
        # A kill inside the grace window is not enough engagement to call zero casts a failure.
        start = 20000 - lockdown.NEVER_CAST_GRACE_MS + 1
        quick = trace(drop=NO_CASTS).replace("LD_HIT t=10000", f"LD_HIT t={start}").replace("LD_HIT t=11000",
                                                                                            f"LD_HIT t={start + 1}")
        self.assertEqual(self.evidence(text=quick)["status"], "Completed")
        # SkipBp holds casts on purpose, so zero casts under it is the planned play, not a failure.
        stance = {"kind": "pursue", "skip_bp": 9000}
        skipping = manifest(opponent={"stance": stance}, sample="diagnostic")
        begin = f"LD_EVAL_CASE_BEGIN case=c000a-t index=0 seed=7 subject={S} opponent={O}"
        profile = f"LD_EVAL_PROFILE contender={O} rival={S} site=capture reaction_ms=0 aim_error_cm=0 skip_bp=9000"
        held = self.evidence(text=trace(drop=("o_cast",)).replace(begin, begin + "\n" + profile), plan_manifest=skipping)
        self.assertEqual(held["status"], "Completed", held["reason"])
        self.assertIn("NeverCast", " ".join(lockdown.limitations(manifest(), self.caps)))

    def test_simultaneous_reciprocal_kills_are_an_observed_trade_not_a_win_or_timeout(self):
        value = result(kind="trade")
        value["outcome"]["t_ms"] = 15000
        value["contenders"][0] = contender("subject", 0, S, hp=0, body=False)
        reciprocal_hit = hit(20000, O, S, "580.00", "0.00", "580.00", "580.00", "0.00")
        reciprocal_death = (f"LD_DEATH_RECEIPT contender={S} life=1 respawn_at_ms=35000 t=20000 "
                            f"killer={O} cause=Contender fatal=basic fatal_body={O} assisters=- no_reward=None victim_level=6")
        reciprocal_reward = (f"LD_REWARD t=20000 contender={O} cause=death role=killer xp=140 xp_after=1130 level=6->6 "
                             f"victim={S} victim_life=1 victim_kind=contender")
        text = trace(reciprocal_hit, reciprocal_death, reciprocal_reward)
        out = self.evidence(value, text)
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertEqual(out["metrics"]["duel_score"], {"value": 0, "censored": False})
        self.assertEqual(out["metrics"]["decision_time_ms"], {"value": 15000, "censored": False})
        for invalid in (text.replace(reciprocal_death + "\n", ""),
                        text.replace(reciprocal_hit, reciprocal_hit.replace("t=20000", "t=20001"))):
            self.assertEqual(self.evidence(value, invalid)["status"], "Invalid")
        note = next(line for line in lockdown.limitations(manifest(), self.caps) if "duel_score 为 0" in line)
        self.assertIn("outcome.kind=trade", note)
        self.assertIn("不删失", note, "the report must not call a simultaneous trade timeout censoring")

    def test_non_supply_rewards_at_the_outcome_boundary_are_uncontrolled(self):
        timeout = result(kind="timeout", ended_at_ms=50000)
        timeout["contenders"][1] = contender("opponent", 1, O, hp=10000)
        boundary = f"LD_REWARD t=50000 contender={S} cause=map_event role=recipient xp=40 xp_after=880 level=6->6 "
        out = self.evidence(timeout, trace(boundary, drop=("lethal", "death", "death_reward")))
        self.assertEqual(out["status"], "Invalid")
        self.assertIn("UncontrolledXP", out["reason"])
        after = boundary.replace("t=50000", "t=50001")
        self.assertEqual(self.evidence(timeout, trace(after, drop=("lethal", "death", "death_reward")))["status"], "Completed")
        self.assertEqual(self.evidence()["status"], "Completed", "the deciding kill's own reward is exempt")
        killer_reward = (f"LD_REWARD t=20000 contender={S} cause=death role=killer xp=140 xp_after=1130 level=6->6 "
                         f"victim={O} victim_life=1 victim_kind=contender")
        self.assertIn(killer_reward, trace())
        for original, replacement in (("cause=death", "cause=map_event"), (f"victim={O}", f"victim={CAMP}"),
                                      ("role=killer", "role=assist"), (f"contender={S}", f"contender={O}")):
            with self.subTest(replacement=replacement):
                out = self.evidence(text=trace().replace(killer_reward, killer_reward.replace(original, replacement, 1)))
                self.assertEqual(out["status"], "Invalid")
                self.assertIn("UncontrolledXP", out["reason"])
        extra = f"LD_REWARD t=20000 contender={O} cause=map_event role=recipient xp=40 xp_after=880 level=6->6 "
        self.assertIn("UncontrolledXP", self.evidence(text=trace(extra))["reason"])

    def test_contamination_and_missing_evidence_invalidate_the_case(self):
        cases = {
            "ExternalInteraction": trace(hit(12000, CAMP, S, "30.00", "0.00", "30.00", "580.00", "550.00", "monster_scavenger")),
            "UncontrolledXP": trace(f"LD_REWARD t=12000 contender={S} cause=death role=killer xp=40 xp_after=880 level=6->6 "),
            "SupplyMismatch": trace(drop=("o_reward",)),
            "TraceIncomplete": trace(drop=("death",)),
        }
        for reason, text in cases.items():
            out = self.evidence(text=text)
            self.assertEqual(out["status"], "Invalid", reason)
            self.assertIn(reason, out["reason"])
            self.assertEqual(out["metrics"], {}, "an invalid Case has no metric")
        out = self.evidence(result(killer="other"))
        self.assertIn("ExternalKill", out["reason"])
        value = result()
        value["contenders"][0]["actives"] = []
        self.assertIn("PlanNotReached: the subject ends without a skill", self.evidence(value)["reason"])
        value = result()
        value["contenders"][0]["actives"][1]["id"] = "craft_q_ground"
        self.assertIn("not a crafted delivery of that slot", self.evidence(value)["reason"])
        value = result()
        value["contenders"][1]["supply_status"] = "Pending"
        self.assertIn("SupplyMissing: the opponent supply is Pending", self.evidence(value)["reason"])
        native = result(status="BudgetExceeded", reason="the Case exceeded its wall-clock budget")
        self.assertEqual((self.evidence(native)["status"], self.evidence(native)["reason"]),
                         ("BudgetExceeded", "the Case exceeded its wall-clock budget"))
        self.assertIn("another Case", self.evidence(result(seed="8"))["reason"])
        self.assertIn("another schema", self.evidence(result(schema_version=3))["reason"], "the old result uses the match clock")

    def test_malformed_events_and_terminal_values_are_rejected_without_crashing(self):
        traces = (
            trace().replace("LD_DEATH_RECEIPT contender=", "LD_DEATH_RECEIPT missing=", 1).replace("t=20000 killer=", "t=bad killer=", 1),
            trace().replace("LD_HIT t=10000", "LD_HIT t=missing", 1),
            trace().replace("cause=dev_fixture role=recipient xp=1673", "cause=dev_fixture role=recipient xp=bad", 1),
        )
        for text in traces:
            with self.subTest(trace=text[:60]):
                out = self.evidence(text=text)
                self.assertEqual(out["status"], "Invalid")
                self.assertIn("TraceIncomplete", out["reason"])
        for key, invalid in (("slot", False), ("hp_p2", None), ("actives", [None]), ("actives", [{"id": DEFAULTS["Q"], "slot": "R"}]),
                             ("stat_points", [{"id": "stat_agility", "points": -1}]), ("unspent_points", True)):
            value = result()
            value["contenders"][0][key] = invalid
            with self.subTest(field=key, value=invalid):
                out = self.evidence(value)
                self.assertEqual(out["status"], "Invalid")
                self.assertIn("TraceIncomplete", out["reason"])
        value = result()
        del value["contenders"][0]["stat_points"]
        self.assertIn("terminal progression are missing", self.evidence(value)["reason"])
        premature = result(kind="timeout", ended_at_ms=49999)
        self.assertIn("ended before the duel horizon",
                      self.evidence(premature, trace(drop=("lethal", "death", "death_reward")))["reason"])

    def test_a_post_horizon_kill_in_old_evidence_is_not_a_valid_result(self):
        value = result()
        value["outcome"]["t_ms"] = 45001
        late = trace().replace("t=20000", "t=50001")
        value["ended_at_ms"] = 50016
        out = self.evidence(value, late)
        self.assertEqual(out["status"], "Invalid")
        self.assertIn("after the duel horizon", out["reason"])

    def test_a_hit_line_that_contradicts_itself_is_an_evidence_violation(self):
        broken = trace().replace("hp_lost=40.00 hp=620.00->580.00", "hp_lost=40.00 hp=620.00->590.00")
        out = self.evidence(text=broken)
        self.assertTrue(any("hp_lost 40.0" in item for item in out["violations"]), out["violations"])
        self.assertEqual(lockdown.hit_violations(lockdown.parse_line(hit(1, S, O, "1.00", "0.00", "2.00", "5.00", "3.00"))[1]),
                         ["LD_HIT t=1 hp_lost + absorbed exceeds dmg"])
        # A shield drains the unmitigated hit: 100 raw on 100 resistance and a 100 shield logs dmg 50, the shield's share 50
        # and a drain of 100, and no HP lost; that is a legal line.
        shielded = hit(2, S, O, "50.00", "50.00", "0.00", "620.00", "620.00").replace("absorbed=50.00", "absorbed=50.00 drained=100.00")
        self.assertEqual(lockdown.hit_violations(lockdown.parse_line(shielded)[1]), [])
        thin = shielded.replace("drained=100.00", "drained=40.00")
        self.assertEqual(lockdown.hit_violations(lockdown.parse_line(thin)[1]), ["LD_HIT t=2 drained is less than absorbed"])

    def test_branch_label_and_prefix(self):
        reference = manifest()["design"]["arms"][0]["plan"]["subject"]
        subject = {"build": [{"step": "deliver", "at": "opening_rest", "delivery": "craft_q_ground", "slot": "Q"},
                             *reference["build"]]}
        text = trace(delivery(100, S, "Q", "craft_q_ground", forgot=DEFAULTS["Q"]),
                     build_line(200, "AllocatePoints", points="0,0,3,0,0"),
                     build_line(5300, "AllocatePoints", points="21,0,0,0,0", level=8), drop=("s_points",))
        value = result()
        value["contenders"][0].update(planned_steps=3, steps_committed=3, stat_points=stat_points(21, 0, 3, 0, 0))
        plan = manifest(subject=subject)
        out = self.evidence(value, text, plan)
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertEqual(out["facts"]["label"], "SetDelivery craft_q_ground slot=Q")
        prefix = json.loads(out["facts"]["prefix"])
        self.assertEqual(prefix["branch"], {"position": 0})
        self.assertTrue(out["facts"]["random_fingerprint"])
        # The reference arm is compared at the same decision point, on the same (empty) prefix.
        same = self.evidence(value, text, plan, {"case_id": "c000a-t", "seed": "7", "arm": "ref", "block": "c000a", "side": 0})
        self.assertEqual(same["facts"]["prefix"], out["facts"]["prefix"])

    def test_the_native_limits_and_schemas_are_the_drivers(self):
        header = (ROOT / "Source/Lockdown/Public/Probes/LDBuildEvaluationProbe.h").read_text(encoding="utf-8")
        self.assertIn(f"inline constexpr int32 MaxCases = {lockdown.NATIVE_MAX_CASES};", header)
        self.assertEqual(self.caps["limits"]["max_cases_per_run"], lockdown.NATIVE_MAX_CASES)
        self.assertIn(f'InputSchema[] = TEXT("{lockdown.NATIVE_INPUT_SCHEMA}");', header)
        self.assertIn(f'ResultSchema[] = TEXT("{lockdown.NATIVE_RESULT_SCHEMA}");', header)
        self.assertIn(f'RunSchema[] = TEXT("{lockdown.NATIVE_RUN_SCHEMA}");', header)
        self.assertIn(f"InputSchemaVersion = {lockdown.NATIVE_INPUT_SCHEMA_VERSION};", header)
        self.assertIn(f"ResultSchemaVersion = {lockdown.NATIVE_RESULT_SCHEMA_VERSION};", header)


class WorkshopEvidenceTest(AdapterCase):
    """Every planned build step is proven committed, in order and as planned, from the authority LD_BUILD and LD_CARD records
    and the terminal cards; anything else is Invalid with the precise reason."""

    def workshop(self, value=None, text=None, plan=None):
        return self.evidence(value or workshop_result(), text if text is not None else workshop_trace(),
                             plan or manifest(subject=WORKSHOP, sample="diagnostic"))

    def test_a_committed_workshop_plan_completes_with_its_build_facts(self):
        out = self.workshop()
        self.assertEqual(out["status"], "Completed", out["reason"])
        steps = out["facts"]["build_steps"]["subject"]
        self.assertEqual([(step["kind"], step["card"], step.get("target"), step.get("points")) for step in steps],
                         [("SetDelivery", DEFAULTS["Q"], None, "-"), ("SetDelivery", DEFAULTS["W"], None, "-"),
                          ("SetDelivery", DEFAULTS["E"], None, "-"),
                          ("SetDelivery", "craft_q_ground", None, "-"),
                          ("AllocatePoints", "-", None, "0,0,3,0,0"),
                          ("InstallCard", "build_blaze", "Skill:craft_q_ground", None),
                          ("UninstallCard", "build_blaze", "-", None),
                          ("InstallCard", "card_live_wire", "Body:Fire", None),
                          ("InstallCard", "build_blaze", "Skill:craft_q_ground", None),
                          ("AllocatePoints", "-", None, "21,0,0,0,0")],
                         "the skipped card offers are the policy's own, never steps")
        self.assertEqual(out["facts"]["grants"]["subject"][0]["card_offers"], "0")
        installed = {row["id"]: row for row in out["facts"]["builds"]["subject"]["cards"] if row["installed"]}
        self.assertEqual((installed["card_live_wire"]["element"], installed["build_blaze"]["target_id"]), ("Fire", "craft_q_ground"))

    def test_a_missing_or_refused_step_is_invalid(self):
        out = self.workshop(text=workshop_trace(drop=("w_encore",)))
        self.assertEqual(out["status"], "Invalid")
        self.assertIn("TraceIncomplete: the subject has 6 LD_BUILD and LD_CARD records for 7 planned build steps", out["reason"])
        out = self.workshop(workshop_result(steps_committed=4))
        self.assertIn("PlanNotReached: the subject committed 4 of 7 planned build steps", out["reason"])
        refused = workshop_result(steps_committed=2, profile_phase="Failed",
                                  profile_failure="build step 3 (InstallCard build_blaze): no stored copy of the card "
                                                  "(the seeded level cards did not grant it)")
        refused.update(status="Invalid", reason="subject plan refused: build step 3 (InstallCard build_blaze)")
        out = self.workshop(refused)
        self.assertEqual(out["status"], "Invalid")
        self.assertEqual(out["reason"], "PlanNotReached: the subject build step 3 (InstallCard build_blaze): no stored copy "
                                        "of the card (the seeded level cards did not grant it)")
        out = self.workshop(workshop_result(planned_steps=0))
        self.assertIn("TraceIncomplete: the native subject plan has 0 build steps, planned 7", out["reason"])

    def test_a_step_committed_otherwise_than_planned_is_invalid(self):
        variants = {
            "committed target=Body:Water, planned Body:Fire": {"w_wire": WORKSHOP_LINES["w_wire"].replace("Body:Fire", "Body:Water")},
            "committed target=Skill:craft_q_directional, planned Skill:craft_q_ground":
                {"w_encore": WORKSHOP_LINES["w_encore"].replace("Skill:craft_q_ground", "Skill:craft_q_directional")},
            "committed card=craft_q_self, planned craft_q_ground":
                {"w_deliver": WORKSHOP_LINES["w_deliver"].replace("card=craft_q_ground", "card=craft_q_self")},
            "replaced no delivery": {"w_deliver": WORKSHOP_LINES["w_deliver"].replace(f"forgot={DEFAULTS['Q']}", "forgot=x")
                                     .replace("forgot=x", "forgot=-")},
            "committed points=0,3,0,0,0, planned 0,0,3,0,0": {"w_points": WORKSHOP_LINES["w_points"].replace("0,0,3,0,0", "0,3,0,0,0")},
            "committed card=build_frost, planned build_blaze":
                {"w_encore_1": WORKSHOP_LINES["w_encore_1"].replace("card=build_blaze", "card=build_frost")},
            "committed installed=0, planned 1": {"w_encore_1": WORKSHOP_LINES["w_encore_1"].replace("installed=1", "installed=0")},
            "committed after the opening rest": {"w_points": WORKSHOP_LINES["w_points"].replace("t=200", "t=5200")},
            "committed after the opening rest": {"w_encore_1": WORKSHOP_LINES["w_encore_1"].replace("t=400", "t=5012")},
            "committed before the field": {"w_body": WORKSHOP_LINES["w_body"].replace("t=5500", "t=4900")},
            "has no authority time in order before the outcome": {"w_body": WORKSHOP_LINES["w_body"].replace("t=5500", "t=20001")},
        }
        for expected, replace in variants.items():
            with self.subTest(expected=expected):
                out = self.workshop(text=workshop_trace(replace=replace))
                self.assertEqual(out["status"], "Invalid")
                self.assertIn(expected, out["reason"])
        out = self.workshop(text=workshop_trace(drop=("field_enter",)))
        self.assertIn("TraceIncomplete: no single LD_FIELD_ENTER of the first field", out["reason"])
        extra = build_line(5600, "AllocatePoints", points="1,0,0,0,0", level=6)
        self.assertIn("8 LD_BUILD and LD_CARD records for 7 planned build steps", self.workshop(text=workshop_trace(extra))["reason"],
                      "a planned build sends nothing else")

    def test_terminal_cards_must_be_where_the_plan_put_them(self):
        extra_card = workshop_cards() + [card("build_tape", 5)]
        self.assertIn("PresetNotApplied: the subject ends with cards", self.workshop(workshop_result(cards=extra_card))["reason"])
        moved = workshop_cards()
        moved[0] = card("build_blaze", 1, True, "Skill", "craft_q_directional")
        self.assertIn("PlanNotReached: the subject ends with installed cards", self.workshop(workshop_result(cards=moved))["reason"])
        water = workshop_cards()
        water[1]["element"] = "Water"
        self.assertIn("ends with installed cards", self.workshop(workshop_result(cards=water))["reason"])
        extra = workshop_cards()
        extra.append(card("card_third_breath", 3, True, "Basic"))
        self.assertIn("ends with installed cards", self.workshop(workshop_result(cards=extra))["reason"])
        for broken in ([{"id": "build_blaze"}], [dict(workshop_cards()[0], installed=1)], "x"):
            with self.subTest(cards=broken):
                out = self.workshop(workshop_result(cards=broken))
                self.assertIn("TraceIncomplete: native contender identities or terminal progression are missing", out["reason"])

    def test_an_unplanned_side_keeps_the_production_rule_unchecked(self):
        out = self.evidence()
        self.assertEqual(out["status"], "Completed", out["reason"])
        self.assertEqual(len(out["facts"]["build_steps"]["opponent"]), 4, "the production builds are facts, not plan evidence")

    def test_same_cards_different_uses_branch_on_the_shared_prefix(self):
        def arms(first, second):
            plan = manifest(subject=first, design="decision", sample="diagnostic")
            plan["design"].pop("reference")
            plan["design"]["arms"] = [{"id": "a", "plan": {"subject": first, "opponent": {}}},
                                      {"id": "b", "plan": {"subject": second, "opponent": {}}}]
            return plan

        def judged(plan, arm, text, value=None):
            case_id = f"c000a-{arm}"
            value = value or workshop_result()
            value["case_id"] = case_id
            text = text.replace("LD_EVAL_CASE_BEGIN case=c000a-t", f"LD_EVAL_CASE_BEGIN case={case_id}")
            out = self.evidence(value, text, plan, {"case_id": case_id, "seed": "7", "arm": arm, "side": 0})
            self.assertEqual(out["status"], "Completed", out["reason"])
            return out["facts"]

        water = copy.deepcopy(WORKSHOP)
        water["build"][4]["element"] = "water"
        plan = arms(WORKSHOP, water)
        self.assertEqual(lockdown.branch_point(plan["design"]), 4,
                         "the delivery, the opening points and two field card steps come first")
        fire = judged(plan, "a", workshop_trace())
        self.assertEqual(fire["label"], "InstallCard card_live_wire target=Body:Fire")
        cards = workshop_cards()
        cards[1]["element"] = "Water"
        other = judged(plan, "b", workshop_trace(replace={"w_wire": WORKSHOP_LINES["w_wire"].replace(":Fire", ":Water")}),
                       workshop_result(cards=cards))
        self.assertEqual(other["label"], "InstallCard card_live_wire target=Body:Water")
        self.assertEqual(fire["prefix"], other["prefix"], "the same history up to the element choice")
        prefix = json.loads(fire["prefix"])
        self.assertEqual(prefix["branch"], {"position": 4})
        self.assertEqual([step["kind"] for step in prefix["builds"]], ["SetDelivery"] * 2 + ["AllocatePoints", "InstallCard", "UninstallCard"],
                         "the production deliveries and the planned steps before the element choice")


class ReplayAndIdentityTest(AdapterCase):
    def test_canonical_events_name_roles_and_stop_at_the_end(self):
        events, spatial = lockdown.canonical_events(trace(hit(25000, S, O, "1.00", "0.00", "1.00", "0.00", "0.00")), result())
        self.assertTrue(all(S not in line and O not in line for line in events))
        self.assertTrue(any(line.startswith("LD_HIT t=20000 src=subject") for line in events))
        self.assertTrue(any(line.startswith("LD_BUILD t=5283 contender=opponent kind=SetDelivery") for line in events))
        self.assertFalse(any("t=25000" in line for line in events), "events after the Case's end are not compared")
        self.assertEqual(spatial["opponent@6000"], (-100.0, 5.0, 0.0))
        self.assertNotIn("subject@21000", spatial)

    def test_canonical_events_compare_cast_counts(self):
        # A replay that differs only in its releases diverges; the end's own advance keeps its LD_CAST.
        cast = f"LD_CAST t=12000 contender={S} life=2 casts=1 added=1"
        late = f"LD_CAST t=20017 contender={S} life=2 casts=2 added=1"
        with_casts, _ = lockdown.canonical_events(trace(cast, late), result())
        without, _ = lockdown.canonical_events(trace(cast), result())
        self.assertIn("LD_CAST t=12000 contender=subject life=2 casts=1 added=1", with_casts)
        self.assertIn("LD_CAST t=20017 contender=subject life=2 casts=2 added=1", with_casts)
        self.assertNotEqual(with_casts, without)
        beyond, _ = lockdown.canonical_events(trace(cast, f"LD_CAST t=20100 contender={S} life=2 casts=2 added=1"), result())
        self.assertEqual(beyond, without)

    @staticmethod
    def swapped(text, first, second):
        lines = text.splitlines()
        a = next(i for i, line in enumerate(lines) if line.startswith(first))
        b = next(i for i, line in enumerate(lines) if line.startswith(second))
        lines[a], lines[b] = lines[b], lines[a]
        return "\n".join(lines) + "\n"

    def test_canonical_events_accept_engine_order_of_independent_same_tick_preparation(self):
        base, _ = lockdown.canonical_events(trace(), result())
        for first, second in ((f"LD_BUILD t=33 contender={S}", f"LD_BUILD t=33 contender={O}"),
                              (f"LD_BUILD t=5300 contender={S}", f"LD_BUILD t=5300 contender={O}")):
            events, _ = lockdown.canonical_events(self.swapped(trace(), first, second), result())
            self.assertEqual(events, base, first)
        relative, _ = lockdown.canonical_events(trace().replace("generation=2", "generation=7"), result(generation=7))
        self.assertEqual(relative, base, "the process-wide match generation is relative to the Case")
        self.assertTrue(any("generation=case" in line for line in base))

    def test_canonical_events_keep_every_causal_or_cross_tick_order(self):
        base, _ = lockdown.canonical_events(trace(), result())
        same_tick_hits = trace(hit(12000, S, O, "1.00", "0.00", "1.00", "520.00", "519.00"),
                               hit(12000, O, S, "2.00", "0.00", "2.00", "580.00", "578.00"))
        hits, _ = lockdown.canonical_events(same_tick_hits, result())
        swapped_hits, _ = lockdown.canonical_events(
            self.swapped(same_tick_hits, f"LD_HIT t=12000 src={S}", f"LD_HIT t=12000 src={O}"), result())
        self.assertNotEqual(hits, swapped_hits, "combat events at one tick keep their authority order")
        own = trace().replace(f"LD_BUILD t=5300 contender={O}",
                              build_line(5300, "SetDelivery", "craft_q_ground", level=6)
                              + f"\nLD_BUILD t=5300 contender={O}")
        own_events, _ = lockdown.canonical_events(own, result())
        own_swapped, _ = lockdown.canonical_events(
            self.swapped(own, f"LD_BUILD t=5300 contender={S} kind=AllocatePoints", f"LD_BUILD t=5300 contender={S} kind=SetDelivery"),
            result())
        self.assertNotEqual(own_events, own_swapped, "one contender's own commands keep their order")
        across, _ = lockdown.canonical_events(
            self.swapped(trace(), f"LD_BUILD t=5283 contender={O}", f"LD_BUILD t=5300 contender={S}"), result())
        self.assertNotEqual(across, base, "commands at different ticks are never reordered")
        foreign, _ = lockdown.canonical_events(trace().replace("LD_EVAL_FIELD_SPAWN t=5000 generation=2",
                                                               "LD_EVAL_FIELD_SPAWN t=5000 generation=3"), result())
        self.assertNotEqual(foreign, base, "another match's generation is still a difference")
        interleaved = trace().replace(
            f"LD_BUILD t=5300 contender={O}",
            hit(5300, S, O, "1.00", "0.00", "1.00", "620.00", "619.00") + f"\nLD_BUILD t=5300 contender={O}")
        split, _ = lockdown.canonical_events(interleaved, result())
        split_swapped, _ = lockdown.canonical_events(
            self.swapped(interleaved, f"LD_BUILD t=5300 contender={S}", f"LD_BUILD t=5300 contender={O}"), result())
        self.assertNotEqual(split, split_swapped, "a combat event between commands ends the reorderable run")

    def test_replay_evidence_contains_terminal_build_and_heartbeat_resources(self):
        run = {"schema": lockdown.NATIVE_RUN_SCHEMA, "schema_version": lockdown.NATIVE_RESULT_SCHEMA_VERSION,
               "content_root": CONTENT_ROOT, "run_id": "r",
               "passed": True, "fixed_time_step": True, "seed_derivation": 1, "fixed_delta_seconds": 1 / 60,
               "product_version": "0.10.0", "engine_version": "5.8.4", "source_commit": "abc", "source_dirty": "false"}
        frozen = manifest()
        frozen["resolved"] = {"run_id": "r"}
        case = {"case_id": "c000a-t", "seed": "7", "arm": "t", "side": 0}
        binary = {"editor_sha256": "a" * 64, "module_sha256": "b" * 64}
        runner = {"binary_digests": binary, "binary_digests_after": dict(binary), "exit_code": 0, "timed_out": False}
        snapshot = lockdown.replay_evidence(case, frozen, self.caps, run, runner, result(), trace())
        self.assertEqual(snapshot["problems"], [])
        terminal = snapshot["terminal"]["contenders"]["subject"]
        self.assertEqual(terminal["hp_p2"], 31000)
        self.assertEqual(terminal["actives"], BUILDS["subject"]["actives"])
        self.assertEqual(terminal["stat_points"], BUILDS["subject"]["stat_points"])
        self.assertEqual(terminal["unspent_points"], 0)
        self.assertEqual(snapshot["resources"][0]["momentum"], "50.00/100.00")
        value = result()
        del value["contenders"][0]["actives"]
        snapshot = lockdown.replay_evidence(case, frozen, self.caps, run, runner, value, trace())
        self.assertTrue(any("terminal contender build" in problem for problem in snapshot["problems"]))
        malformed = trace().replace("momentum=50.00/100.00 shield=0.00", "shield=0.00", 1)
        snapshot = lockdown.replay_evidence(case, frozen, self.caps, run, runner, result(), malformed)
        self.assertTrue(any("lacks resource" in problem for problem in snapshot["problems"]))
        snapshot = lockdown.replay_evidence(case, frozen, self.caps, run, runner, result(), "")
        self.assertTrue(any("both duelists" in problem for problem in snapshot["problems"]))
        snapshot = lockdown.replay_evidence(case, frozen, self.caps, run, runner, result(status="BudgetExceeded"), trace())
        self.assertTrue(any("not the completed" in problem for problem in snapshot["problems"]))
        changed = dict(runner, binary_digests_after={"editor_sha256": "a" * 64, "module_sha256": "c" * 64})
        snapshot = lockdown.replay_evidence(case, frozen, self.caps, run, changed, result(), trace())
        self.assertTrue(any("binary identity" in problem for problem in snapshot["problems"]))

    def test_run_identity(self):
        good = {"schema": lockdown.NATIVE_RUN_SCHEMA, "schema_version": lockdown.NATIVE_RESULT_SCHEMA_VERSION,
                "content_root": self.caps["content"]["digest"].upper(),
                "fixed_time_step": True, "seed_derivation": 1}
        self.assertEqual(lockdown.identity_problems(good, self.caps), [])
        self.assertTrue(lockdown.identity_problems(dict(good, schema_version=3), self.caps), "the old run uses the match clock")
        self.assertTrue(lockdown.identity_problems(dict(good, content_root="0" * 64), self.caps))
        self.assertTrue(lockdown.identity_problems(dict(good, fixed_time_step=False), self.caps))
        self.assertTrue(lockdown.identity_problems(dict(good, seed_derivation=2), self.caps))


if __name__ == "__main__":
    unittest.main()

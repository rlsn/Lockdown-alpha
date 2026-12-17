"""Lockdown Demo adapter of the build evaluation core (docs/systems/BUILD_EVALUATION.md).

It describes what the current runtime can evaluate, from the catalog the native game loads (demo_content.json, whose
manifest digest is the native catalog root), and turns the native Host driver's evidence into Case statuses, metrics and
facts. It reads the authority LD_* lines the Host log contract already defines; it never evaluates damage, draws offers or
cards or decides an outcome itself. A definition that is not in the runtime catalog has no native handler and is
unsupported.

Modular skill crafting: the Q/W/E skills are crafted delivery rows (craft_<slot>_<delivery>). Every empty unlocked slot
takes the production delivery (LDOpponentPolicy::SelectDelivery); without a build list the production AI rule
(LDOpponentPolicy::DecideFollowUpBuild) does every build command. Workshop (review §4, spec §19): a side's build list owns
every other build command: the native evaluation policy sends exactly its steps, in order, through the players' build
commands when growth's gate admits them, and the production rule never builds for that side. Supported steps: a delivery
change of a slot, exact points per stat, a card install on a named place (a delivery a deliver step placed, the innate D or
the body, which carries the basic attack; Y25 with its element), an uninstall and a respec. Cards are mechanics. A planned side skips every card offer (spec §6.4);
its cards are the level cards of its plan, one per level its supply crosses, received on the field with the supply. A step
the seeded Case cannot carry out ends Invalid (PlanNotReached), never forced. Every step's commit is verified against the
authority LD_BUILD or LD_CARD record and the terminal cards. NPC purchases, forgetting and card offer picks are not plannable
and are refused as UnsupportedDecision with their reason.
"""

import hashlib
import json
import math
import re
from pathlib import Path

import DemoContent

ADAPTER_ID = "lockdown-demo"
ADAPTER_VERSION = 27
# LDBuildEvaluation::MaxCases and MaxBuildSteps of the native driver (LDBuildEvaluationProbe.h); a larger plan is refused
# before any run.
NATIVE_MAX_CASES = 500
NATIVE_MAX_BUILD_STEPS = 32
NATIVE_INPUT_SCHEMA = "lockdown.build_evaluation.native_input"
NATIVE_RESULT_SCHEMA = "lockdown.build_evaluation.native_result"
NATIVE_RUN_SCHEMA = "lockdown.build_evaluation.native_run"
NATIVE_INPUT_SCHEMA_VERSION = 7
NATIVE_RESULT_SCHEMA_VERSION = 8
SEED_DERIVATION = 1
CAST_LAG_MS = 50
# Sample validity, not a balance target: a duelist that holds a skill and casts none over this much engagement
# (every active is ready at the field entry) did not exercise its build, so the Case is Invalid (NeverCast).
NEVER_CAST_GRACE_MS = 5000
# Stances that walk into the rival: a timeout with no hit between two of them is an approach failure (NoEngagement); a
# kite, hold, guard or strafe stance may keep its distance on purpose, so such a timeout stays a censored result.
ENGAGING_STANCES = ("pursue", "burst")
ROLES = ("subject", "opponent")
PUBLIC_PLACE_KINDS = ("Spawn", "Camp", "Capture", "Dorm", "Airdrop")
CATALOG_EVIDENCE = "in the runtime catalog the native importer accepted (it refuses any definition without a handler)"
CANONICAL_TAGS = ("LD_EVAL_CARD_PRESET", "LD_EVAL_FIELD_SPAWN", "LD_BUILD", "LD_CARD", "LD_REWARD", "LD_LEVEL_UP",
                  "LD_HIT", "LD_DEATH_RECEIPT", "LD_CAST")
# Growth commands that mutate only their own contender's record, with any draw seeded by (match, contender, request)
# (LDDevelopmentDirector.cpp ApplyBuild, DrawHead's OfferSeed(match, contender, ordinal)); two AI controllers'
# commands in one tick follow engine actor-tick order.
INDEPENDENT_PREPARATION_TAGS = ("LD_BUILD", "LD_CARD")
FIELD = re.compile(r'(\w+)=("(?:[^"\\]|\\.)*"|\S*)')
GUID = re.compile(r"\b[0-9A-F]{32}\b")
DEFINITION = re.compile(r"^[a-z][a-z0-9_]*$")
P2 = re.compile(r"^-?\d+\.\d{2}$")
SLOTS = ("Q", "W", "E")
# Build windows of duel_site: the opening rest R0 (after the supply, which arrives there; cards, deliveries and points) and
# the field (points only: the server refuses cards and deliveries to a living field body).
WINDOWS = ("opening_rest", "field")
# Y25's element choices and their authority log names (LDLog::EnumName of ELDDemoElement).
ELEMENTS = {"fire": "Fire", "water": "Water", "electric": "Electric"}
# A card's place by its form (ELDCardTargetKind log names); a build or skill card names its crafted skill instead.
CARD_PLACES = {"dash": "Dash", "body": "Body"}
FORM_PLACE = {"dash": "dash", "body": "body", "skill": None, "build": None}
# The payload ops that give a crafted skill its displace term (LDEffectOps Clauses C(Displace)): a build card that requires
# "displace" (补一脚) needs one of them on its host, from its delivery or a card installed on it before.
DISPLACE_OPS = frozenset({"knockback", "pull", "bag"})
# The crafted deliveries (LDSkillCraftDetail::IsCasterDelivery); a registry row without Deliveries delivers on all four.
CASTER_DELIVERIES = ("GroundPoint", "DirectionProjectile", "Unit", "Self")
# Planned build steps: their capability decision, the authority kind (ELDBuildCommandKind) and their fields. Card steps are
# logged as LD_CARD, the others as LD_BUILD.
STEPS = {
    "allocate_points": ("allocate_points", "AllocatePoints", ("points",)),
    "install": ("install_card", "InstallCard", ("card", "target", "element")),
    "uninstall": ("uninstall_card", "UninstallCard", ("card",)),
    "deliver": ("set_delivery", "SetDelivery", ("delivery", "slot")),
    "respec": ("respec_points", "Respec", ()),
}
CARD_STEPS = ("install", "uninstall")
REQUIRED_FIELDS = {"install": ("card", "target"), "uninstall": ("card",), "allocate_points": ("points",),
                   "deliver": ("delivery", "slot")}
# Spec §5: these never open on the field.
REST_ONLY = ("respec",)
# Build steps a living field body may not take (the server's FieldBuild refusal).
FIELD_CLOSED = ("deliver",)
# Decisions a plan may name that the current runtime does not carry out as planned, with the reason; the plan is refused
# as UnsupportedDecision. Build steps by their step name.
UNPLANNABLE = {
    "forget": ("forget_active", "a crafted slot is never emptied; a deliver step changes its delivery"),
    "pick_card": ("pick_card", "a planned side skips every card offer (the draw is random); its cards are its level_cards"),
}
UNPLANNABLE_STEPS = ("forget", "pick_card")

METRICS = {
    "duel_score": {"unit": "score", "kind": "score", "direction": "higher_better",
                   "description": "+1 the subject killed the opponent, -1 the subject died first, 0 simultaneous trade or timeout"},
    "damage_dealt_hp": {"unit": "hp", "kind": "continuous", "direction": "higher_better",
                        "description": "HP the opponent lost to the subject's committed hits up to the outcome (shield absorption excluded)"},
    "damage_taken_hp": {"unit": "hp", "kind": "continuous", "direction": "lower_better",
                        "description": "HP the subject lost to the opponent's committed hits up to the outcome"},
    "subject_hp_end_bp": {"unit": "basis points", "kind": "continuous", "direction": "higher_better",
                          "description": "the subject's HP share when the Case ended (0 when dead)"},
    "decision_time_ms": {"unit": "ms", "kind": "time_to_event", "direction": "descriptive",
                         "description": "authority time from first-field entry to the first duelist death, censored at the duel timeout"},
    "engage_to_kill_ms": {"unit": "ms", "kind": "time_to_event", "direction": "descriptive",
                          "description": "authority time from the first committed hit between the duelists to the first duelist "
                                         "death (time to kill), censored at the duel timeout (counted from the duel start when "
                                         "no hit landed)"},
    "subject_casts": {"unit": "casts", "kind": "continuous", "direction": "descriptive",
                      "description": "the subject's Q/W/E releases (LD_CAST) from first-field entry to the outcome "
                                     "(and the outcome's own advance, at most 50 ms later)"},
    "opponent_casts": {"unit": "casts", "kind": "continuous", "direction": "descriptive",
                       "description": "the opponent's Q/W/E releases (LD_CAST) from first-field entry to the outcome "
                                      "(and the outcome's own advance, at most 50 ms later)"},
    "subject_empowers": {"unit": "empowers", "kind": "continuous", "direction": "descriptive",
                         "description": "the subject's empowerments (LD_EMPOWER applied; a prepaid delivery is not another) from first-field "
                                        "entry to the outcome; 0 in a run without auto-empower"},
    "opponent_empowers": {"unit": "empowers", "kind": "continuous", "direction": "descriptive",
                          "description": "the opponent's empowerments (LD_EMPOWER applied; a prepaid delivery is not another) from first-field "
                                         "entry to the outcome; 0 in a run without auto-empower"},
}
# Auto-empower is a Host-wide switch (-LDEmpower, optionally -LDEmpowerHost=<entry> for every contender without a chosen
# host): one run is all off or all on, so off/on is compared across two runs of the same seeds. An AI picks its own host
# unless empower_host forces one for both duelists.
EMPOWER_HOSTS = ("Basic", "Q", "W", "E", "D")
# Host-wide experiment switches a duel_site scenario may add (host_switches): the -LDProto* prototypes (LDProtoFlags);
# RunBuildEvaluation.ps1 passes them after the empower switches and the runner record must match.
HOST_SWITCH = re.compile(r"-LDProto[A-Za-z][A-Za-z0-9]*(?:=[A-Za-z0-9_.]+)?")
# One empowerment is one applied line (the release that paid). A prepaid line is the delivery of an empowerment an earlier
# applied release already paid for (a Q that empowers the next basic): paid 0, host and serial of the delivering action.
EMPOWER_DONE = ("applied",)


# ---------------------------------------------------------------- capabilities

def _content_paths(project_root):
    data = Path(project_root) / "Content" / "Lockdown" / "Data" / "Demo"
    return data / "manifest.json", data / "demo_content.json", data / "world.json"


def product_version(project_root):
    section = None
    for line in (Path(project_root) / "Config" / "DefaultGame.ini").read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
        elif section == "/Script/EngineSettings.GeneralProjectSettings" and line.startswith("ProjectVersion="):
            return line.split("=", 1)[1].strip()
    return "unknown"


def cumulative_xp(progression):
    out = [0]
    for step in progression["xp_to_next"]:
        out.append(out[-1] + step)
    return out


def level_for(progression, xp):
    return sum(1 for threshold in cumulative_xp(progression) if threshold <= xp)


def _ratio_bp(effect, key):
    value = effect.get(key)
    return int(value.get("bp", 0)) if isinstance(value, dict) else 0


def _delivers(registry, mode, op):
    """LDSkillCraft::Delivers: a payload op the delivery Mode hands to what it reaches (its registry row's Deliveries)."""
    row = registry.get(op, {})
    return "Payload" in row.get("Flags", ()) and mode in row.get("Deliveries", CASTER_DELIVERIES)


def _effect_acts(registry, mode, effect):
    """LDSkillCraft::EffectActs with any host shape (ELDSkillHost::Any), as LDSkillCraft::Fits asks it."""
    op = effect["op"]
    if op in ("craft_cost", "skill_element"):
        return False
    if op == "reshape":
        return (_ratio_bp(effect, "area") > 10000 or _ratio_bp(effect, "range") > 0 or _ratio_bp(effect, "control") > 0
                or (_ratio_bp(effect, "far_ratio") > 0 and mode != "Self"))
    if op == "delivery_amp":
        return effect.get("delivery") in ("any", mode)
    return "Payload" not in registry.get(op, {}).get("Flags", ()) or _delivers(registry, mode, op)


def card_fits(registry, card, mode):
    """LDSkillCraft::Fits (rule A): a build card fits a delivery that delivers every payload it carries and that one of its
    effects acts on."""
    effects = card.get("effects", [])
    if card.get("form") != "build" or any(not _delivers(registry, mode, effect["op"]) for effect in effects
                                          if "Payload" in registry.get(effect["op"], {}).get("Flags", ())):
        return False
    return any(_effect_acts(registry, mode, effect) for effect in effects)


def _card_costs(card):
    """The bound costs LDSkillCraft::Castable adds per copy: craft_cost momentum (p2) and health (bp), and K12's health per
    momentum (hp_cost, bp)."""
    momentum = bound_hp = hp_cost = 0
    for effect in card.get("effects", []):
        if effect["op"] == "craft_cost":
            momentum += int(effect.get("momentum", {}).get("p2", 0))
            bound_hp += _ratio_bp(effect, "hp")
        elif effect["op"] == "hp_cost":
            hp_cost += _ratio_bp(effect, "ratio")
    return {"momentum_cost_p2": momentum, "bound_hp_bp": bound_hp, "hp_cost_bp": hp_cost}


def _recipe_fits(recipe, mode):
    return recipe["delivery"] == "any" or recipe["delivery"] == mode


def _held_copies(entry, installed, elements):
    return sum(1 for index, card in enumerate(installed)
               if card == entry["card"] and (entry.get("element") is None
                                             or (elements[index] if index < len(elements) else None) == entry["element"]))


def recipe_supersedes(wider, narrower):
    """LDSkillCraft::Supersedes: Wider asks at least every copy Narrower asks (a copy holding Narrower's element where it
    names one) and strictly more copies in all, or as many on a named delivery where Narrower is any."""
    if wider is narrower or "body" in (wider["delivery"], narrower["delivery"]):
        return False
    for entry in narrower["cards"]:
        asked = sum(other["copies"] for other in wider["cards"] if other["card"] == entry["card"]
                    and (entry.get("element") is None or other.get("element") == entry["element"]))
        if asked < entry["copies"]:
            return False
    wider_copies = sum(entry["copies"] for entry in wider["cards"])
    narrower_copies = sum(entry["copies"] for entry in narrower["cards"])
    return wider_copies > narrower_copies or (wider_copies == narrower_copies and narrower["delivery"] == "any"
                                              and wider["delivery"] != "any")


def matched_recipes(recipes, mode, installed, elements=()):
    """LDSkillCraft::MatchRecipes (配方 1C): every skill recipe of the delivery whose cards the installed copies hold (a copy
    counts toward every recipe naming its card), less the ones a wider completed recipe contains, in table order."""
    held = [recipe for recipe in recipes if recipe["delivery"] != "body" and _recipe_fits(recipe, mode)
            and all(_held_copies(entry, installed, elements) >= entry["copies"] for entry in recipe["cards"])]
    return [recipe for recipe in held if not any(recipe_supersedes(other, recipe) for other in held)]


def recipe_waivers(completed, installed, elements=()):
    """LDSkillCraft::RecipeWaivers: for each completed recipe the first copies of each of its cards it asks (the entries
    naming an element first); one flag per installed copy, a copy two recipes ask waived once."""
    waived = [False] * len(installed)
    for recipe in completed:
        taken = [False] * len(installed)
        for named in (True, False):
            for entry in recipe["cards"]:
                if (entry.get("element") is not None) != named:
                    continue
                left = entry["copies"]
                for index, card in enumerate(installed):
                    if left <= 0:
                        break
                    chosen = elements[index] if index < len(elements) else None
                    if taken[index] or card != entry["card"] or (named and entry["element"] != chosen):
                        continue
                    taken[index] = waived[index] = True
                    left -= 1
    return waived


def waive_craft_cost(effect):
    """LDSkillCraft::WaiveCraftCost: a component copy's craft_cost binds no momentum, health or windup (its cooldown, self
    slow and vulnerability stay; hp_cost is no craft cost)."""
    if effect["op"] != "craft_cost":
        return effect
    return {key: value for key, value in effect.items()
            if not (key in ("hp", "windup") or (key == "momentum" and int(value.get("p2", 0)) > 0))}


def skill_costs(content, ability_id, installed, elements=(), non_attack=False):
    """The bound costs of a crafted skill with these build cards on it (copies repeated, ids), as the native compile charges
    them (LDSkillCraft::Compose and Castable): the blank's momentum plus every copy's craft_cost momentum, the component copies
    of the recipes they complete (matched_recipes) waived, at SKILL.NonAttackCostRatio on a 非攻击 slot (rounded up), paid up
    to MOMENTUM.Max; the bound health (bp, held at 90% of max health) and the extra windup (ms) of the copies not waived.
    waived_momentum_p2: what the waiver saved before the 非攻击 share."""
    ability = next(row for row in content["abilities"] if row["id"] == ability_id)
    cards = {row["id"]: row for row in content["cards"]}
    completed = matched_recipes(content["recipes"], ability["target"]["mode"], installed, elements) if len(installed) >= 2 else []
    waived = recipe_waivers(completed, installed, elements)
    cost = int(ability.get("momentum_cost", {}).get("p2", 0))
    bound_hp = windup = saved = 0
    for index, card in enumerate(installed):
        row = cards[card]
        if row["form"] != "build":
            continue
        for effect in row["effects"]:
            if effect["op"] != "craft_cost":
                continue
            paid = waive_craft_cost(effect) if waived[index] else effect
            momentum = int(paid.get("momentum", {}).get("p2", 0))
            saved += int(effect.get("momentum", {}).get("p2", 0)) - momentum
            cost += momentum
            bound_hp += _ratio_bp(paid, "hp")
            windup += int(paid.get("windup", {}).get("ms", 0))
    if non_attack:
        share = int(content["parameters"]["SKILL.NonAttackCostRatio"]["bp"])
        cost = cost // 10000 * share + (cost % 10000 * share + 9999) // 10000
    bar = int(content["parameters"]["MOMENTUM.Max"]["p2"])
    return {"recipes": [recipe["id"] for recipe in completed], "waived": waived, "momentum_cost_p2": cost,
            "paid_momentum_p2": min(cost, bar) if bar > 0 else cost, "bound_hp_bp": min(bound_hp, 9000),
            "windup_ms": windup, "waived_momentum_p2": saved}


def describe(project_root):
    manifest_path, content_path, world_path = _content_paths(project_root)
    content = json.loads(content_path.read_text(encoding="utf-8"))
    world = json.loads(world_path.read_text(encoding="utf-8"))
    registry = DemoContent.effect_op_rows(Path(project_root))
    mechanics = {}
    for ability in content["abilities"]:
        mechanics[ability["id"]] = {"status": "Supported", "kind": "delivery",
                                    "slot": ability["id"].split("_")[1].upper(),
                                    "target_mode": ability["target"]["mode"],
                                    "effect_ops": sorted({effect["op"] for effect in ability.get("effects", [])}),
                                    "momentum_cost_p2": int(ability.get("momentum_cost", {}).get("p2", 0)),
                                    "evidence": CATALOG_EVIDENCE}
    for stat in content["stats"]:
        mechanics[stat["id"]] = {"status": "Supported", "kind": "stat", "evidence": CATALOG_EVIDENCE}
    for card in content["cards"]:
        mechanics[card["id"]] = {
            "status": "Supported", "kind": "card", "form": card["form"], "type": card["type"], "vocab": list(card["vocab"]),
            "choose_element": list(card.get("choose_element", [])),
            "requires": list(card.get("requires", [])),
            "effect_ops": [effect["op"] for effect in card.get("effects", [])],
            "fits": [mode for mode in CASTER_DELIVERIES if card_fits(registry, card, mode)],
            **_card_costs(card),
            "evidence": CATALOG_EVIDENCE}
    places = sorted(anchor["id"] for anchor in world["anchors"] if anchor["kind"] in PUBLIC_PLACE_KINDS)
    progression = content["progression"]
    boss_appear_ms = int(content["boss"]["appear_at"]["ms"])
    first_field_ms = int(content["parameters"]["MATCH.FieldSegmentSec"][0]["ms"])
    return {
        "schema": "build_evaluation.capabilities", "schema_version": 1,
        "adapter": {"id": ADAPTER_ID, "version": ADAPTER_VERSION},
        "content": {"id": "lockdown-demo-content", "version": product_version(project_root),
                    "digest": hashlib.sha256(manifest_path.read_bytes()).hexdigest(),
                    "abilities": len(content["abilities"]), "stats": len(content["stats"]),
                    "cards": len(content["cards"])},
        "mechanics": mechanics,
        # 配方 1C: every recipe a skill completes acts (a wider completed recipe supersedes one it contains) and its component
        # copies pay no craft_cost momentum, health or windup (skill_costs, the native LDSkillCraft::Compose rule).
        "recipes": {recipe["id"]: {"delivery": recipe["delivery"],
                                   "cards": [[entry["card"], entry["copies"], entry.get("element")] for entry in recipe["cards"]],
                                   "effect_ops": [effect["op"] for effect in recipe["effects"]],
                                   "waives_component_craft_cost": recipe["delivery"] != "body"}
                    for recipe in content["recipes"]},
        "decisions": {
            "set_delivery": {"description": "build step deliver: a crafted delivery row of that slot replaces the slot's "
                                            "delivery (the production delivery is placed in every empty unlocked slot first); "
                                            "its build cards move to the new delivery, those it cannot carry go back to the "
                                            "library, then the moved ones left without a term (ApplySetDelivery); a cost "
                                            "past the bar keeps every card (it folds into cooldown)"},
            "empower_host": {"description": "auto-empower only: the side's host (Basic, Q, W, E or D) submitted through the "
                                            "authority's host command when the match starts, instead of the AI's own pick or "
                                            "the scenario-wide empower_host"},
            "breakout_preset": {"description": "a DEV breakout sample (LDBreakoutPresets) applied at the field entry instead of "
                                               "the side's XP supply: its max-level cards and points",
                                "sample_classes": ["diagnostic"]},
            "preset_level_cards": {"description": "the card each card-offer level (2..level, every CARDS.OfferEveryLevels) of the supply gives instead of its offer "
                                                  "(a planned side skips every card offer)", "sample_classes": ["diagnostic"]},
            "allocate_points": {"description": "build step allocate_points: exact points per stat id in one command; a planned "
                                               "build spends every point its supply earns, or none when the side sets "
                                               "keep_points_unspent"},
            "install_card": {"description": "build step install: a stored copy of a level card onto its place (a crafted "
                                            "skill an earlier deliver step placed, the innate D or the body; Y25 with its "
                                            "element), within the workshop capacity of the supply's level; a build card on a "
                                            "delivery that carries it with the host terms it requires (copies stack, no card "
                                            "excludes another, a cost past the bar folds into cooldown)"},
            "uninstall_card": {"description": "build step uninstall: an installed copy back to the library (any window)"},
            "respec_points": {"description": "build step respec, rest window only: every allocated point back"},
        },
        "scenarios": {
            "duel_site": {
                "evidence_level": "NativeSpatial",
                "sample_classes": ["legal_search", "diagnostic"],
                "sides": 2,
                "budget_classes": ["standard"],
                "metrics": list(METRICS),
                "parameters": {"site": places, "clear_camps": [False, True],
                               "duel_timeout_ms": [1000, min(first_field_ms, boss_appear_ms) - 1],
                               "first_field_ms": first_field_ms,
                               "supply_xp": [0, cumulative_xp(progression)[-1]],
                               "empower": [False, True], "empower_host": list(EMPOWER_HOSTS),
                               "host_switches": HOST_SWITCH.pattern,
                               "xp_to_next": progression["xp_to_next"],
                               # R0 opens only Q; W and E open in the later rests.
                               "open_slots": 1,
                               "card_capacity_base": int(content["parameters"]["CARDS.CapacityBase"]),
                               "card_levels_per_slot": int(content["parameters"]["CARDS.LevelsPerSlot"]),
                               "card_offer_every_levels": int(content["parameters"]["CARDS.OfferEveryLevels"]),
                               "momentum_max_p2": int(content["parameters"]["MOMENTUM.Max"]["p2"]),
                               "opening_points": int(content["parameters"]["GROWTH.OpeningPoints"]),
                               "points_per_level": int(content["parameters"]["GROWTH.PointsPerLevel"]),
                               "stat_design_order": [stat["id"] for stat in
                                                     sorted(content["stats"], key=lambda row: row["native_id"])]},
                "description": ("A Listen Host of L_Demo runs one ordinary match per Case: the Host only orchestrates; two AI "
                                "contenders place their deliveries from a T=0 XP supply, build by their "
                                "planned build steps (or, without them, by the production AI rule), walk to a public place and "
                                "fight each other with the production engagement until a death or the duel timeout. With "
                                "clear_camps every camp group leaves the field once the initial camps stand and stays away "
                                "for the duel (an evaluation fixture; the map and its camps are unchanged)."),
            }
        },
        "metrics": METRICS,
        "limits": {"max_cases_per_run": NATIVE_MAX_CASES},
        "random_streams": {
            "seeded": ["card offers (MatchSecret)", "critical rolls", "spawn anchors and AI opening timing",
                       "airdrop points", "AI contender and session identities"],
            "unseeded": ["leader notice circle (ledger identity)", "camp member and effect identities (not ordering inputs)"],
        },
    }


# ---------------------------------------------------------------- plans

def _side_plan(plan, role):
    side = plan.get(role)
    if (not isinstance(side, dict)
            or set(side) - {"level_cards", "build", "stance", "keep_points_unspent", "breakout_preset", "empower_host"}):
        raise ValueError(f"plan.{role}: an object with optional level_cards, build, stance, keep_points_unspent, "
                         "breakout_preset and empower_host")
    if "empower_host" in side and side["empower_host"] not in EMPOWER_HOSTS:
        raise ValueError(f"plan.{role}.empower_host: one of {', '.join(EMPOWER_HOSTS)}")
    preset = side.get("breakout_preset")
    if preset is not None and (not isinstance(preset, str) or not preset.startswith("breakout_")):
        raise ValueError(f"plan.{role}.breakout_preset: a DEV breakout sample id (breakout_*)")
    if not isinstance(side.get("keep_points_unspent", False), bool):
        raise ValueError(f"plan.{role}.keep_points_unspent: true or false")
    _level_cards(plan, role)
    _stance(plan, role)


def _level_cards(plan, role):
    cards = plan[role].get("level_cards", [])
    if (not isinstance(cards, list) or len(cards) > MAX_LEVEL_CARDS
            or any(not isinstance(card, str) or not DEFINITION.fullmatch(card) for card in cards)):
        raise ValueError(f"plan.{role}.level_cards: at most {MAX_LEVEL_CARDS} card ids (copies may repeat)")
    return cards


MAX_LEVEL_CARDS = 23


def card_levels(level, every=1):
    """The levels 2..level a supply crosses that CARDS.OfferEveryLevels divides: each gives one card offer, replaced by
    one level card."""
    return [n for n in range(2, level + 1) if n % every == 0]


def card_capacity(params, level):
    return params["card_capacity_base"] + (level - 1) // params["card_levels_per_slot"]


STANCE_KINDS = ("kite", "burst", "hold", "guard", "strafe")
STANCE_STANDOFF_CM = (200, 2000)
STANCE_THRESHOLD_BP = (1000, 9000)
STANCE_LEASH_CM = (500, 5000)
# Operation knobs (any stance, each optional) and their native limits; an absent knob is its default (exact play, no
# warning dodge, no lead aim, the dash free for chases). lead_aim and reserve_dash are flags.
OPERATION_KNOBS = {"reaction_ms": (0, 1500), "aim_error_cm": (0, 400), "skip_bp": (0, 9000), "warning_react_ms": (0, 1500)}
OPERATION_FLAGS = ("lead_aim", "reserve_dash")
OPERATION_DEFAULTS = {"reaction_ms": 0, "aim_error_cm": 0, "skip_bp": 0, "warning_react_ms": -1, "lead_aim": False,
                      "reserve_dash": False}


def _stance(plan, role):
    """The optional engagement stance (absent: the production pursue): {"kind": "kite"|"burst"|"hold"|"guard"|"strafe",
    "standoff_cm": N, "threshold_bp": N (guard only, required), "leash_cm": N (optional)}, each with the optional operation
    knobs reaction_ms, aim_error_cm, skip_bp, warning_react_ms and the flags lead_aim and reserve_dash. {"kind": "pursue"} is written only to
    carry knobs."""
    stance = plan[role].get("stance")
    if stance is None:
        return None

    def bounded(key, bounds):
        value = stance[key]
        return isinstance(value, int) and not isinstance(value, bool) and bounds[0] <= value <= bounds[1]

    knobs = (set(OPERATION_KNOBS) | set(OPERATION_FLAGS)) & set(stance) if isinstance(stance, dict) else set()
    if (not isinstance(stance, dict)
            or any(not (isinstance(stance[key], bool) if key in OPERATION_FLAGS else bounded(key, OPERATION_KNOBS[key]))
                   for key in knobs)):
        raise ValueError(f"plan.{role}.stance: optional integer knobs " + ", ".join(
            f"{key} {low}..{high}" for key, (low, high) in OPERATION_KNOBS.items())
            + " and optional true/false " + ", ".join(OPERATION_FLAGS))
    if stance.get("kind") == "pursue":
        if not knobs or set(stance) - knobs - {"kind"}:
            raise ValueError(f"plan.{role}.stance: a pursue stance carries only operation knobs, at least one "
                             f"(omit the stance to pursue exactly)")
        return {key: stance[key] for key in ("kind", *OPERATION_KNOBS, *OPERATION_FLAGS) if key in stance}
    guard = stance.get("kind") == "guard"
    keys = {"kind", "standoff_cm"} | ({"threshold_bp"} if guard else set())
    if (stance.get("kind") not in STANCE_KINDS or not keys <= set(stance)
            or set(stance) - keys - {"leash_cm"} - knobs or not bounded("standoff_cm", STANCE_STANDOFF_CM)
            or (guard and not bounded("threshold_bp", STANCE_THRESHOLD_BP))
            or ("leash_cm" in stance and not bounded("leash_cm", STANCE_LEASH_CM))):
        raise ValueError(f"plan.{role}.stance: {{\"kind\": kite|burst|hold|guard|strafe, \"standoff_cm\": "
                         f"{STANCE_STANDOFF_CM[0]}..{STANCE_STANDOFF_CM[1]}, \"threshold_bp\": "
                         f"{STANCE_THRESHOLD_BP[0]}..{STANCE_THRESHOLD_BP[1]} (guard only), optional \"leash_cm\": "
                         f"{STANCE_LEASH_CM[0]}..{STANCE_LEASH_CM[1]}}} (omit it to pursue)")
    return {key: stance[key] for key in ("kind", "standoff_cm", "threshold_bp", "leash_cm", *OPERATION_KNOBS, *OPERATION_FLAGS)
            if key in stance}


def operation_knobs(plan, role):
    """The role's planned operation knobs, each its default when not written."""
    stance = _stance(plan, role) or {}
    return {key: stance.get(key, default) for key, default in OPERATION_DEFAULTS.items()}


def _definition(value, where):
    if not isinstance(value, str) or not DEFINITION.fullmatch(value):
        raise ValueError(f"{where}: a definition id")
    return value


def _build_step(step, where):
    """One planned build step in its normalized shape (the native input's); unplannable steps keep only step and at."""
    if not isinstance(step, dict) or step.get("step") not in set(STEPS) | set(UNPLANNABLE_STEPS):
        raise ValueError(f"{where}: an object whose step is one of {sorted(set(STEPS) | set(UNPLANNABLE_STEPS))}")
    kind = step["step"]
    if step.get("at") not in WINDOWS:
        raise ValueError(f"{where}.at: one of {list(WINDOWS)}")
    if kind in UNPLANNABLE_STEPS:
        return {"step": kind, "at": step["at"]}
    fields = STEPS[kind][2]
    unknown = set(step) - {"step", "at"} - set(fields)
    missing = [key for key in REQUIRED_FIELDS.get(kind, ()) if key not in step]
    if unknown or missing:
        raise ValueError(f"{where}: {kind} takes {['step', 'at', *fields]} (unknown {sorted(unknown)}, missing {missing})")
    out = {"step": kind, "at": step["at"]}
    for key in ("card", "delivery"):
        if key in step:
            out[key] = _definition(step[key], f"{where}.{key}")
    if "slot" in step:
        if step["slot"] not in SLOTS:
            raise ValueError(f"{where}.slot: one of {list(SLOTS)}")
        out["slot"] = step["slot"]
    if "target" in step:
        target = step["target"]
        if not isinstance(target, str) or (target not in CARD_PLACES and not DEFINITION.fullmatch(target)):
            raise ValueError(f"{where}.target: dash, body or a crafted skill's id")
        out["target"] = target
    if "element" in step:
        if step["element"] not in ELEMENTS:
            raise ValueError(f"{where}.element: one of {list(ELEMENTS)}")
        out["element"] = step["element"]
    if "points" in step:
        points = step["points"]
        if (not isinstance(points, dict) or not points
                or any(isinstance(count, bool) or not isinstance(count, int) or not 1 <= count <= 255 for count in points.values())):
            raise ValueError(f"{where}.points: an object of stat ids to 1..255 points")
        out["points"] = {_definition(stat, f"{where}.points"): count for stat, count in sorted(points.items())}
    return out


def _side_build(plan, role):
    """The side's planned build steps in order; empty when the production rule builds for it."""
    steps = plan[role].get("build", [])
    if not isinstance(steps, list) or len(steps) > NATIVE_MAX_BUILD_STEPS:
        raise ValueError(f"plan.{role}.build: a list of at most {NATIVE_MAX_BUILD_STEPS} steps")
    return [_build_step(step, f"plan.{role}.build[{index}]") for index, step in enumerate(steps)]


class _Workshop:
    """A planned side's cards and Q/W/E deliveries as the server holds them (LDProgression). One copy per level card, in the
    preset's receipt (serial) order, each stored or on its place; an install takes the first stored copy and an uninstall the
    first installed one (LDEvaluationPolicy FindCard). A crafted skill's legality is what the adapter models of
    LDSkillCraft: Fits and the displace term (not the other host terms). Product decision 2026-12: no exclusive key, no
    exclusion and no cost ceiling refuses a card (a cost past the bar folds into cooldown, LDSkillCraft::FoldOverBar)."""

    def __init__(self, caps, level_cards):
        self.rows = caps["mechanics"]
        self.copies = [{"card": card, "place": None, "element": None} for card in level_cards]
        self.placed = {}

    def installed(self):
        return [copy for copy in self.copies if copy["place"]]

    def stored(self, card):
        return sum(1 for copy in self.copies if copy["card"] == card and not copy["place"])

    def on(self, skill):
        return [copy for copy in self.copies if copy["place"] == skill]

    def host_ops(self, skill, cards):
        ops = set(self.rows.get(skill, {}).get("effect_ops", ()))
        for card in cards:
            ops.update(self.rows.get(card, {}).get("effect_ops", ()))
        return ops

    def offending(self, skill, cards):
        """LDSkillCraft::Legal: the index of the newest card that misses the displace term (Provided over the blank and every
        card, its own too); None when legal."""
        ops = self.host_ops(skill, cards)
        out = None
        for index, card in enumerate(cards):
            if "displace" in self.rows.get(card, {}).get("requires", ()) and not ops & DISPLACE_OPS:
                out = index
        return out

    def _reclaim_dependents(self, skill):
        """ProgressionReclaimDependents: the newest offending card goes back to the library until the skill is legal."""
        while True:
            copies = self.on(skill)
            index = self.offending(skill, [copy["card"] for copy in copies])
            if index is None:
                return
            copies[index]["place"] = copies[index]["element"] = None

    def install(self, card, place, element=None):
        copy = next((copy for copy in self.copies if copy["card"] == card and not copy["place"]), None)
        if copy:
            copy["place"], copy["element"] = place, element
        return copy

    def uninstall(self, card):
        """ApplyUninstallCard: the cards that needed a term only it gave go back with it."""
        copy = next((copy for copy in self.copies if copy["card"] == card and copy["place"]), None)
        if copy:
            left = copy["place"]
            copy["place"] = copy["element"] = None
            if left not in CARD_PLACES:
                self._reclaim_dependents(left)
        return copy

    def deliver(self, slot, delivery):
        """ApplySetDelivery: the slot's cards the new delivery can carry move to it (CardTargetReason: a build card it Fits),
        the others go back to the library; then the moved cards left missing a term, the newest first
        (ProgressionReclaimDependents). A cost past the bar sends no card back (LDSkillCraft::FoldOverBar)."""
        old = self.placed.get(slot)
        self.placed[slot] = delivery
        if not old:
            return
        mode = self.rows.get(delivery, {}).get("target_mode")
        for copy in self.on(old):
            row = self.rows.get(copy["card"], {})
            if row.get("form") == "build" and mode not in row.get("fits", ()):
                copy["place"] = copy["element"] = None
            else:
                copy["place"] = delivery
        self._reclaim_dependents(delivery)


def _build_needs(role, steps, caps, supply_xp, level_cards, keep_unspent=False):
    """What a planned build needs, and what duel_site provably cannot give it. Cards come only from the plan's level cards,
    received with the supply at the start of the opening rest; a skill a card names is one an earlier deliver step placed.
    Cards and deliveries change only in a rest (the server refuses them to a living field body), and the opening rest
    opens only Q; the field may only allocate points.
    keep_unspent: the plan leaves every earned point unspent (a bare build), so its point steps must net to zero."""
    params = caps["scenarios"]["duel_site"]["parameters"]
    rows = caps["mechanics"]
    level = level_for({"xp_to_next": params["xp_to_next"]}, supply_xp)
    earned = params["opening_points"] + params["points_per_level"] * (level - 1)
    capacity = card_capacity(params, level)
    unlocked = params["open_slots"]
    # The plan's cards and deliveries as the server holds them after each step.
    workshop = _Workshop(caps, level_cards)
    allocated = 0
    field = False
    mechanics, decisions, problems = set(), set(), []
    for index, step in enumerate(steps):
        kind, at = step["step"], step["at"]
        decisions.add(STEPS[kind][0])
        where = f"plan.{role}.build[{index}] ({kind})"

        def problem(text):
            problems.append(f"IllegalDecision: {where}: {text}")

        if at == "opening_rest" and field:
            problem("the steps run in order and the opening rest comes before the field")
        field |= at == "field"
        target = step.get("target")
        names = [step.get("card"), step.get("delivery"), *step.get("points", {})]
        if target and target not in CARD_PLACES:
            names.append(target)
        names = [name for name in names if name]
        mechanics.update(names)
        if any(name not in rows for name in names):
            continue
        card = step.get("card")
        row = rows.get(card, {})
        if card and row.get("kind") != "card":
            problem(f"{card} is a {row.get('kind')}, not a card")
            continue
        if kind in REST_ONLY and at != "opening_rest":
            problem("a rest-window command (spec §5); duel_site has no rest window after the opening one")
            continue
        if kind in FIELD_CLOSED and at == "field":
            problem("deliveries change only in a rest (FieldBuild); duel_site's only rest is the opening one")
            continue
        if kind == "install":
            if workshop.stored(card) == 0:
                problem(f"no stored copy of {card}: the level cards give {level_cards.count(card)}")
            if len(workshop.installed()) >= capacity:
                problem(f"the workshop of level {level} holds {capacity} cards")
            place = FORM_PLACE.get(row.get("form"))
            held_here = not place and target not in CARD_PLACES and rows.get(target, {}).get("kind") == "delivery" \
                and target in workshop.placed.values()
            if place and target != place:
                problem(f"a {row.get('form')} card goes on the {place}")
            elif not place and (target in CARD_PLACES or rows.get(target, {}).get("kind") != "delivery"):
                problem(f"a build card names a crafted skill, not {target}")
            elif not place and target not in workshop.placed.values():
                problem(f"cannot prove {target} is held here: place it with an earlier deliver step")
            choices_of = row.get("choose_element", [])
            if bool(choices_of) != ("element" in step):
                problem(f"{card} {'chooses one of ' + str(choices_of) if choices_of else 'takes no element'}")
            elif "element" in step and step["element"] not in choices_of:
                problem(f"{card} chooses one of {choices_of}")
            if held_here and row.get("form") == "build" and rows[target]["target_mode"] not in row.get("fits", ()):
                problem(f"the {rows[target]['target_mode']} delivery of {target} cannot carry {card} (LDSkillCraft::Fits)")
            with_card = [copy["card"] for copy in workshop.on(target)] + [card] if not place else []
            if not place and "displace" in row.get("requires", ()) and not workshop.host_ops(target, with_card) & DISPLACE_OPS:
                problem(f"{card} requires a host that displaces: install a push or pull card on {target} before it")
            workshop.install(card, place or target, step.get("element"))
        elif kind == "uninstall":
            if not workshop.uninstall(card):
                problem(f"no copy of {card} is installed by an earlier step")
        elif kind == "allocate_points":
            wrong = [stat for stat in step["points"] if rows[stat]["kind"] != "stat"]
            if wrong:
                problem(f"{wrong} are not stats")
            allocated += sum(step["points"].values())
            if allocated > earned:
                problem(f"{allocated} points allocated by here; the supply earns {earned}")
        elif kind == "respec":
            if not allocated:
                problem("no point is allocated by an earlier step")
            allocated = 0
        elif kind == "deliver":
            delivery = rows.get(step["delivery"], {})
            slot_index = SLOTS.index(step["slot"])
            if delivery.get("kind") != "delivery" or delivery.get("slot") != step["slot"]:
                problem(f"{step['delivery']} is not a crafted delivery of slot {step['slot']}")
            elif slot_index >= unlocked:
                problem(f"slot {step['slot']} is not unlocked: the opening rest opens only Q")
            elif workshop.placed.get(step["slot"]) == step["delivery"]:
                problem(f"slot {step['slot']} already holds {step['delivery']}")
            else:
                workshop.deliver(step["slot"], step["delivery"])
    if keep_unspent and not steps:
        problems.append(f"IllegalDecision: plan.{role}.keep_points_unspent needs a planned build; without one the production "
                        "rule allocates every point")
    elif keep_unspent and allocated:
        problems.append(f"IllegalDecision: plan.{role}.build leaves {allocated} points allocated; keep_points_unspent keeps "
                        f"all {earned} earned points unspent")
    elif steps and not keep_unspent and allocated != earned:
        problems.append(f"IllegalDecision: plan.{role}.build allocates {allocated} of the {earned} points its supply earns; a "
                        "planned build owns every build command, so it spends every earned point (spec §4.1) unless the side "
                        "sets keep_points_unspent")
    return mechanics, decisions, problems


def requirements(scenario, plan, caps):
    if set(plan) - set(ROLES):
        raise ValueError(f"plan: only {ROLES}")
    supply = scenario["parameters"]["supply_xp"]
    mechanics, decisions, problems = set(), set(), []
    for role in ROLES:
        _side_plan(plan, role)
        level_cards = _level_cards(plan, role)
        steps = _side_build(plan, role)
        unplannable = [(index, step["step"]) for index, step in enumerate(steps) if step["step"] in UNPLANNABLE_STEPS]
        for index, kind in unplannable:
            decision, reason = UNPLANNABLE[kind]
            problems.append(f"UnsupportedDecision: {decision} (plan.{role}.build[{index}]): {reason}")
        if not unplannable:
            needs = _build_needs(role, steps, caps, supply[role], level_cards,
                                 plan[role].get("keep_points_unspent", False))
            mechanics |= needs[0]
            decisions |= needs[1]
            problems += needs[2]
        if plan[role].get("breakout_preset"):
            decisions.add("breakout_preset")
        if plan[role].get("empower_host"):
            decisions.add("empower_host")
            if scenario["parameters"].get("empower") is not True:
                problems.append(f"IllegalScenario: plan.{role}.empower_host needs the scenario's empower true")
        if level_cards:
            decisions.add("preset_level_cards")
            mechanics.update(level_cards)
            params = caps["scenarios"]["duel_site"]["parameters"]
            level = level_for({"xp_to_next": params["xp_to_next"]}, supply[role])
            offered = card_levels(level, params["card_offer_every_levels"])
            if len(level_cards) != len(offered):
                problems.append(f"IllegalDecision: plan.{role}.level_cards needs {len(offered)} cards for levels 2..{level}")
            for card in level_cards:
                kind = caps["mechanics"].get(card, {}).get("kind")
                if kind and kind != "card":
                    problems.append(f"IllegalDecision: {card} is a {kind}, not a card")
    return {"mechanics": sorted(mechanics), "decisions": sorted(decisions), "problems": problems}


def scenario_problems(scenario, caps):
    if scenario["kind"] != "duel_site":
        return []
    params = scenario["parameters"]
    spec = caps["scenarios"]["duel_site"]["parameters"]
    problems = []
    unknown = set(params) - {"site", "duel_timeout_ms", "supply_xp", "clear_camps", "empower", "empower_host", "host_switches"}
    if unknown:
        problems.append(f"IllegalScenario: unknown duel_site parameters {sorted(unknown)}")
    if "clear_camps" in params and not isinstance(params["clear_camps"], bool):
        problems.append("IllegalScenario: clear_camps is true or false")
    if params.get("site") not in spec["site"]:
        problems.append(f"IllegalScenario: site {params.get('site')} is not a public place of this world")
    timeout = params.get("duel_timeout_ms")
    low, high = spec["duel_timeout_ms"]
    if isinstance(timeout, bool) or not isinstance(timeout, int) or not low <= timeout <= high:
        problems.append(f"IllegalScenario: duel_timeout_ms must be {low}..{high} (the duel must end before the first field ends or the Boss appears)")
    supply = params.get("supply_xp")
    low, high = spec["supply_xp"]
    if not isinstance(supply, dict) or set(supply) != set(ROLES) or any(
            isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high for value in supply.values()):
        problems.append(f"IllegalScenario: supply_xp names subject and opponent, each {low}..{high} XP")
    if not isinstance(params.get("empower", False), bool):
        problems.append("IllegalScenario: empower is true or false (the Host-wide -LDEmpower switch)")
    if "empower_host" in params and (params.get("empower") is not True or params["empower_host"] not in EMPOWER_HOSTS):
        problems.append(f"IllegalScenario: empower_host needs empower true and is one of {', '.join(EMPOWER_HOSTS)}")
    switches = params.get("host_switches", [])
    if not isinstance(switches, list) or any(not isinstance(item, str) or not HOST_SWITCH.fullmatch(item) for item in switches):
        problems.append("IllegalScenario: host_switches lists Host experiment switches -LDProto<Name>[=<value>] "
                        "(value: letters, digits, '.', '_')")
    elif len(set(switches)) != len(switches):
        problems.append("IllegalScenario: host_switches repeats a switch")
    return problems


def engine_switches(manifest):
    """The Host command-line switches the manifest's scenario needs (RunBuildEvaluation.ps1 passes them)."""
    params = manifest["scenario"]["parameters"]
    empower = (["-LDEmpower"] + ([f"-LDEmpowerHost={params['empower_host']}"] if params.get("empower_host") else [])
               if params.get("empower") else [])
    return empower + list(params.get("host_switches", []))


def runner_problems(manifest, runner):
    switches = runner.get("engine_switches", [])
    expected = engine_switches(manifest)
    if switches != expected:
        return [f"the Host ran with switches {switches or 'none'}, the scenario needs {expected or 'none'}"]
    return []


def native_input(run_id, manifest, caps, cases):
    plans = {arm["id"]: arm["plan"] for arm in manifest["design"]["arms"]}
    params = manifest["scenario"]["parameters"]
    out = []
    for case in cases:
        plan = plans[case["arm"]]
        subject_slot = case["side"]
        contenders = []
        for role, slot in (("subject", subject_slot), ("opponent", 1 - subject_slot)):
            _side_plan(plan, role)
            row = {"role": role, "slot": slot, "supply_xp": params["supply_xp"][role],
                   "level_cards": _level_cards(plan, role), "build": _side_build(plan, role)}
            stance = _stance(plan, role)
            if stance is not None:
                row["stance"] = stance
            if plan[role].get("breakout_preset"):
                row["breakout_preset"] = plan[role]["breakout_preset"]
            if plan[role].get("empower_host"):
                row["empower_host"] = plan[role]["empower_host"]
            contenders.append(row)
        row = {"case_id": case["case_id"], "seed": case["seed"], "site": params["site"],
               "duel_timeout_ms": params["duel_timeout_ms"], "wall_timeout_s": manifest["budget"]["case_wall_timeout_s"],
               "contenders": contenders}
        if params.get("clear_camps"):
            row["clear_camps"] = True
        out.append(row)
    return {"schema": NATIVE_INPUT_SCHEMA, "schema_version": NATIVE_INPUT_SCHEMA_VERSION, "run_id": run_id,
            "content_root": caps["content"]["digest"], "cases": out}


# ---------------------------------------------------------------- evidence

def parse_line(line):
    head, _, rest = line.partition(" ")
    fields = {}
    for key, value in FIELD.findall(rest):
        if value.startswith('"'):
            value = value[1:-1].replace('\\"', '"').replace("\\\\", "\\")
        fields.setdefault(key, value)
    return head, fields


def parse_trace(text):
    return [(tag, fields, line) for tag, fields, line in
            ((*parse_line(line), line) for line in text.splitlines() if line.startswith("LD_"))]


def _hundredths(value):
    """An LDLog::P2 decimal as exact hundredths."""
    negative = value.startswith("-")
    whole, _, fraction = value.lstrip("-").partition(".")
    amount = int(whole) * 100 + int((fraction + "00")[:2])
    return -amount if negative else amount


def _int(fields, key):
    return int(fields[key])


def _roles(result):
    return {row["contender"]: row["role"] for row in result["contenders"]}


def breakout_roles(plan):
    """The sides whose build is a DEV breakout sample: the sample replaces the whole build at the field entry, so the
    ordinary supply, delivery, build-step and level-card evidence does not apply to them (breakout_problems does)."""
    return {role for role in ROLES if plan[role].get("breakout_preset")}


def breakout_problems(events, ids, plan, contenders):
    """Prove each breakout sample was committed once by the authority and that the side ends on it."""
    problems = []
    for role in sorted(breakout_roles(plan)):
        preset = plan[role]["breakout_preset"]
        applied = [fields for tag, fields, _ in events if tag == "LD_DEV_BREAKOUT_PRESET" and fields.get("contender") == ids[role]]
        if len(applied) != 1 or applied[0].get("preset") != preset:
            problems.append(f"PresetNotApplied: the {role} needs exactly one committed {preset}")
            continue
        row, fields = contenders[role], applied[0]
        cards = row["cards"]
        if (not fields.get("level", "").isdigit() or not fields.get("cards", "").isdigit()
                or row["level"] != int(fields["level"]) or len(cards) != int(fields["cards"])):
            problems.append(f"PresetNotApplied: the {role} ends at level {row['level']} with {len(cards)} cards, "
                            f"{preset} committed level {fields.get('level')} with {fields.get('cards')} cards")
    for tag, fields, _ in events:
        if tag == "LD_DEV_BREAKOUT_PRESET" and not any(fields.get("contender") == ids[role] for role in breakout_roles(plan)):
            problems.append("PresetNotApplied: a breakout sample was committed for a side that plans none")
    return problems


def delivery_problems(ids, plan, contenders, caps):
    """Every Q/W/E skill a side ends with is a crafted delivery row of its own slot, and it ends with at least one."""
    problems = []
    for role in ROLES:
        if role in breakout_roles(plan):
            continue
        actives = contenders[role]["actives"]
        if not actives:
            problems.append(f"PlanNotReached: the {role} ends without a skill")
        for active in actives:
            row = caps["mechanics"].get(active["id"], {})
            if row.get("kind") != "delivery" or row.get("slot") != active["slot"]:
                problems.append(f"TraceIncomplete: the {role} holds {active['id']} in {active['slot']}, not a crafted delivery of that slot")
    return problems


CARD_ROW = {"id": str, "serial": int, "installed": bool, "target_kind": str, "target_id": str, "element": str}


def _card_row(row):
    return (isinstance(row, dict) and set(CARD_ROW) <= row.keys()
            and all(isinstance(row[key], kind) and (kind is bool or not isinstance(row[key], bool)) for key, kind in CARD_ROW.items()))


def _card_place(step):
    """The LD_CARD target text of a planned install (DevelopmentCardTargetText): Basic, Dash, Body or Skill:<id>, with Y25's
    element after a colon."""
    target = step["target"]
    text = CARD_PLACES.get(target) or f"Skill:{target}"
    return text + (f":{ELEMENTS[step['element']]}" if "element" in step else "")


def expected_build(step, caps):
    """The fields the authority logs for a committed planned step: LD_CARD for a card step, LD_BUILD otherwise."""
    kind = step["step"]
    if kind in CARD_STEPS:
        return {"kind": STEPS[kind][1], "card": step["card"], "installed": "1" if kind == "install" else "0",
                "target": _card_place(step) if kind == "install" else "-", "stored": "-"}
    order = caps["scenarios"]["duel_site"]["parameters"]["stat_design_order"]
    return {"kind": STEPS[kind][1], "card": step.get("delivery") or "-",
            "slot": step["slot"] if kind == "deliver" else "-",
            "points": ",".join(str(step["points"].get(stat, 0)) for stat in order) if kind == "allocate_points" else "-"}


def planned_cards(steps, caps, level_cards):
    """The installed copies a plan ends with, as (card, target kind, target id, element) with their count: its card and
    deliver steps replayed as the server applies them (_Workshop: a delivery change moves or reclaims the slot's cards)."""
    workshop = _Workshop(caps, level_cards)
    for step in steps:
        if step["step"] == "install":
            workshop.install(step["card"], step["target"], step.get("element"))
        elif step["step"] == "uninstall":
            workshop.uninstall(step["card"])
        elif step["step"] == "deliver":
            workshop.deliver(step["slot"], step["delivery"])
    out = {}
    for copy in workshop.installed():
        target = copy["place"]
        key = (copy["card"], CARD_PLACES.get(target, "Skill"), "" if target in CARD_PLACES else target,
               ELEMENTS.get(copy["element"], "None"))
        out[key] = out.get(key, 0) + 1
    return out


def build_problems(events, ids, plan, contenders, t_out, caps):
    """A planned build owns every build command of its side: one LD_BUILD per planned step, in order, in its window, before
    the outcome, carrying exactly the planned kind, subject, slot, points and placement; the terminal cards agree. The
    skipped card offers (SkipCards) and the production deliveries placed in empty slots (SetDelivery with nothing replaced)
    are the policy's own and are not steps."""
    problems = []
    enters = [fields for tag, fields, _ in events if tag == "LD_FIELD_ENTER" and fields.get("segment") == "0"]
    field_at = int(enters[0]["at_ms"]) if len(enters) == 1 and enters[0].get("at_ms", "").isdigit() else None
    for role in ROLES:
        if role in breakout_roles(plan):
            continue
        steps = _side_build(plan, role)
        row = contenders[role]
        if row["planned_steps"] != len(steps):
            problems.append(f"TraceIncomplete: the native {role} plan has {row['planned_steps']} build steps, planned {len(steps)}")
        if not steps:
            continue
        if row["steps_committed"] != len(steps):
            problems.append(f"PlanNotReached: the {role} committed {row['steps_committed']} of {len(steps)} planned build steps")
        if field_at is None:
            problems.append("TraceIncomplete: no single LD_FIELD_ENTER of the first field places the planned build windows")
        own = [(tag, fields) for tag, fields, _ in events if fields.get("contender") == ids[role]]
        builds = [fields for tag, fields in own
                  if (tag == "LD_BUILD" and not (fields.get("kind") == "SetDelivery" and fields.get("forgot") in (None, "", "-")))
                  or (tag == "LD_CARD" and fields.get("kind") != "SkipCards")]
        if len(builds) != len(steps):
            problems.append(f"TraceIncomplete: the {role} has {len(builds)} LD_BUILD and LD_CARD records for {len(steps)} planned build steps "
                            "(a planned build sends nothing else)")
        supplied = [int(fields["t"]) for tag, fields in own if tag == "LD_REWARD" and fields.get("cause") == "dev_fixture"
                    and fields.get("t", "").isdigit()]
        if field_at is not None and any(at >= field_at for at in supplied):
            problems.append(f"PlanNotReached: the {role} supply arrived after the opening rest")
        previous = -1
        for index, (step, fields) in enumerate(zip(steps, builds)):
            label = f"the {role} build step {index + 1} ({step['step']})"
            t = fields.get("t", "")
            if not t.isdigit() or int(t) < previous or int(t) > t_out:
                problems.append(f"TraceIncomplete: {label} has no authority time in order before the outcome")
                continue
            previous = int(t)
            if field_at is not None and step["at"] == "opening_rest" and previous >= field_at:
                problems.append(f"PlanNotReached: {label} committed after the opening rest")
            if field_at is not None and step["at"] == "field" and previous < field_at:
                problems.append(f"PlanNotReached: {label} committed before the field")
            for key, value in expected_build(step, caps).items():
                if fields.get(key) != value:
                    problems.append(f"PlanNotReached: {label} committed {key}={fields.get(key)}, planned {value}")
            if step["step"] == "deliver" and fields.get("forgot") in (None, "", "-"):
                problems.append(f"TraceIncomplete: {label} replaced no delivery")
        terminal = {}
        for card in row["cards"]:
            if card["installed"]:
                key = (card["id"], card["target_kind"], card["target_id"], card["element"])
                terminal[key] = terminal.get(key, 0) + 1
        planned = planned_cards(steps, caps, _level_cards(plan, role))
        if terminal != planned:
            problems.append(f"PlanNotReached: the {role} ends with installed cards {sorted(terminal.items())}, planned "
                            f"{sorted(planned.items())}")
    return problems


def level_card_problems(events, ids, plan, contenders, t_out, caps, supply):
    """Prove each level-card preset was staged, committed with the supply in place of the level-up card offers and held."""
    problems = []
    params = caps["scenarios"]["duel_site"]["parameters"]
    for role in ROLES:
        if role in breakout_roles(plan):
            continue
        expected = _level_cards(plan, role)
        own = [(index, tag, fields) for index, (tag, fields, _) in enumerate(events) if fields.get("contender") == ids[role]]
        staged = [(index, fields) for index, tag, fields in own if tag == "LD_EVAL_CARD_PRESET"]
        if not expected:
            if staged:
                problems.append(f"PresetNotApplied: the {role} has an unplanned level-card preset")
            continue
        level = level_for({"xp_to_next": params["xp_to_next"]}, supply[role])
        interval = f"1->{level}"
        rewards = [(index, fields) for index, tag, fields in own
                   if tag == "LD_REWARD" and fields.get("cause") == "dev_fixture"]
        grants = [(index, fields) for index, tag, fields in own
                  if tag == "LD_LEVEL_UP" and fields.get("level") == interval]
        if len(staged) != 1 or len(rewards) != 1 or len(grants) != 1:
            problems.append(f"PresetNotApplied: the {role} needs one staged preset, one supply reward and one level-up grant")
        else:
            stage_index, stage = staged[0]
            reward_index, reward = rewards[0]
            grant_index, grant = grants[0]
            times = [entry.get("t", "") for entry in (stage, reward, grant)]
            if (not all(t.isdigit() for t in times) or not stage_index < reward_index < grant_index
                    or not int(times[0]) <= int(times[1]) == int(times[2]) <= t_out
                    or not stage.get("ticket", "").isdigit() or int(stage["ticket"]) <= 0
                    or reward.get("level") != interval
                    or stage.get("cards", "").split(",") != expected or grant.get("card_offers") != "0"):
                problems.append(f"PresetNotApplied: the {role} staged, supplied or granted level cards differ from the plan")
        held = sorted(card["id"] for card in contenders[role]["cards"])
        if held != sorted(expected):
            problems.append(f"PresetNotApplied: the {role} ends with cards {held}, the level cards are {sorted(expected)}")
    return problems


def case_evidence(case, manifest, caps, result, trace_text):
    out = {"status": "Invalid", "reason": "", "metrics": {}, "facts": {}, "violations": []}
    if result.get("schema") != NATIVE_RESULT_SCHEMA or result.get("schema_version") != NATIVE_RESULT_SCHEMA_VERSION:
        out["reason"] = "the native result has another schema"
        return out
    if result.get("case_id") != case["case_id"] or result.get("seed") != case["seed"]:
        out["reason"] = "the native result belongs to another Case or seed"
        return out
    if result.get("status") != "Completed":
        out.update(status=result.get("status", "Faulted"), reason=result.get("reason", ""))
        # The native driver ends a Case Invalid the moment a side's plan cannot run as written (an unoffered active, a
        # card the level cards did not give, a step growth refused): the plan was not reached.
        rows = result.get("contenders")
        failures = [f"the {row.get('role')} {row['profile_failure']}" for row in rows if isinstance(row, dict)
                    and isinstance(row.get("profile_failure"), str) and row["profile_failure"]] if isinstance(rows, list) else []
        if out["status"] == "Invalid" and failures:
            out["reason"] = "PlanNotReached: " + "; ".join(failures)
        return out
    content_root = result.get("content_root")
    if not isinstance(content_root, str) or content_root.lower() != caps["content"]["digest"]:
        out["reason"] = "the native result belongs to another content root"
        return out
    rows = result.get("contenders")
    required = {"role", "slot", "contender", "progression_valid", "profile_bound",
                "supply_xp", "supply_status", "level", "unspent_points",
                "stat_points", "actives", "has_body", "hp_p2", "max_hp_p2", "momentum_p2", "max_momentum_p2",
                "planned_steps", "steps_committed", "cards"}
    integer_fields = ("slot", "level", "unspent_points", "supply_xp", "hp_p2", "max_hp_p2", "momentum_p2", "max_momentum_p2",
                      "planned_steps", "steps_committed")
    if (not isinstance(rows, list) or len(rows) != len(ROLES) or
            any(not isinstance(row, dict) or not required <= row.keys() for row in rows) or
            any(row["role"] not in ROLES for row in rows) or
            {row["role"] for row in rows} != set(ROLES) or
            any(not isinstance(row["contender"], str) or not GUID.fullmatch(row["contender"]) for row in rows) or
            len({row["contender"] for row in rows}) != len(ROLES) or
            any(isinstance(row[key], bool) or not isinstance(row[key], int) or row[key] < 0
                for row in rows for key in integer_fields) or
            any(not isinstance(row[key], bool) for row in rows for key in ("progression_valid", "profile_bound", "has_body")) or
            any(not isinstance(row["supply_status"], str) for row in rows) or
            any(not isinstance(row[key], list) for row in rows for key in ("stat_points", "actives")) or
            any(not isinstance(stat, dict) or not {"id", "points"} <= stat.keys() or not isinstance(stat["id"], str)
                or isinstance(stat["points"], bool) or not isinstance(stat["points"], int) or stat["points"] < 0
                for row in rows for stat in row["stat_points"]) or
            any(not isinstance(active, dict) or not {"id", "slot"} <= active.keys()
                or not isinstance(active["id"], str) or active["slot"] not in SLOTS
                for row in rows for active in row["actives"]) or
            any(not isinstance(row["cards"], list) for row in rows) or
            any(not _card_row(card) for row in rows for card in row["cards"])):
        out["reason"] = "TraceIncomplete: native contender identities or terminal progression are missing"
        return out
    if (not isinstance(result.get("outcome"), dict) or not {"kind", "victim", "killer", "t_ms"} <= result["outcome"].keys() or
            any(isinstance(result.get(key), bool) or not isinstance(result.get(key), int)
                for key in ("generation", "started_at_ms", "ended_at_ms")) or
            any(not isinstance(result["outcome"][key], str) for key in ("kind", "victim", "killer")) or
            isinstance(result["outcome"]["t_ms"], bool) or not isinstance(result["outcome"]["t_ms"], int) or
            result["generation"] <= 0 or result["started_at_ms"] < 0 or result["ended_at_ms"] < result["started_at_ms"]):
        out["reason"] = "TraceIncomplete: native outcome or authority times are missing"
        return out
    if "side" in case and any(row["slot"] != (case["side"] if row["role"] == "subject" else 1 - case["side"]) for row in rows):
        out["reason"] = "TraceIncomplete: the native contender slots do not match the planned side"
        return out
    if not trace_text.strip() or not parse_trace(trace_text):
        out["reason"] = "TraceIncomplete: the native trace is missing or empty"
        return out
    roles = _roles(result)
    ids = {role: contender for contender, role in roles.items()}
    events = parse_trace(trace_text)
    for tag, fields, _ in events:
        if tag in ("LD_HIT", "LD_REWARD", "LD_DEATH_RECEIPT") and not fields.get("t", "").isdigit():
            out["reason"] = f"TraceIncomplete: {tag} has no valid authority time"
            return out
        if tag == "LD_HIT" and any(not fields.get(key) for key in ("src", "victim")):
            out["reason"] = "TraceIncomplete: LD_HIT has no source or victim"
            return out
        if tag == "LD_REWARD" and fields.get("contender") in ids.values() and not fields.get("xp", "").isdigit():
            out["reason"] = "TraceIncomplete: LD_REWARD has no valid XP"
            return out
    out["facts"] = facts(case, manifest, result, events, ids)
    params = manifest["scenario"]["parameters"]
    t0 = int(result["started_at_ms"])
    outcome = result["outcome"]
    duelists = set(ids.values())
    reasons = []
    if result.get("trace_lines") != len(trace_text.splitlines()):
        reasons.append("TraceIncomplete: the captured trace line count does not match the result")
    begins = [fields for tag, fields, _ in events if tag == "LD_EVAL_CASE_BEGIN"]
    starts = [fields for tag, fields, _ in events if tag == "LD_MATCH_STARTED"]
    if (len(begins) != 1 or begins[0].get("case") != case["case_id"] or begins[0].get("seed") != case["seed"]
            or any(begins[0].get(role) != ids[role] for role in ROLES)
            or len(starts) != 1 or starts[0].get("generation") != str(result["generation"])
            or not starts[0].get("started_at_ms", "").isdigit() or int(starts[0]["started_at_ms"]) > t0):
        reasons.append("TraceIncomplete: the Case identity or match-start record is missing or inconsistent")
    fields = [fields for tag, fields, _ in events if tag == "LD_FIELD_ENTER"]
    if (len(fields) != 1 or fields[0].get("generation") != str(result["generation"])
            or fields[0].get("segment") != "0" or fields[0].get("at_ms") != str(t0)
            or fields[0].get("field_t_ms") != "0" or fields[0].get("final") != "0"):
        reasons.append("TraceIncomplete: the first field entry is missing or disagrees with the duel start")
    clears = [fields for tag, fields, _ in events if tag == "LD_EVAL_CAMPS_CLEARED"]
    if params.get("clear_camps") and len(clears) != 1:
        reasons.append("CampsNotCleared: clear_camps has no single LD_EVAL_CAMPS_CLEARED in the Case")
    if not params.get("clear_camps") and clears:
        reasons.append("TraceIncomplete: camps were cleared without clear_camps")
    for role, contender in ids.items():
        spawns = [fields for tag, fields, _ in events if tag == "LD_EVAL_FIELD_SPAWN" and fields.get("contender") == contender]
        if (len(spawns) != 1 or spawns[0].get("t") != str(t0) or spawns[0].get("generation") != str(result["generation"])
                or not spawns[0].get("life", "").isdigit() or int(spawns[0]["life"]) < 1
                or not re.fullmatch(r"-?\d+,-?\d+,-?\d+", spawns[0].get("pos", ""))):
            reasons.append(f"TraceIncomplete: the {role} field spawn is missing, duplicated or inconsistent")
    if result["ended_at_ms"] >= t0 + caps["scenarios"]["duel_site"]["parameters"]["first_field_ms"]:
        reasons.append("TraceIncomplete: the Case crossed the first field boundary")
    if outcome["kind"] == "kill":
        victim = ids.get(outcome["victim"])
        deaths = [fields for tag, fields, _ in events if tag == "LD_DEATH_RECEIPT" and fields.get("contender") == victim]
        lethal = [fields for tag, fields, _ in events if tag == "LD_HIT" and fields.get("victim") == victim and fields.get("lethal") == "1"]
        if not deaths or not lethal:
            reasons.append("TraceIncomplete: the death has no lethal LD_HIT or LD_DEATH_RECEIPT")
            t_out = int(result["ended_at_ms"])
        else:
            t_out = _int(deaths[0], "t")
            if outcome["t_ms"] != t_out - t0 or not t0 <= t_out <= min(result["ended_at_ms"], t0 + int(params["duel_timeout_ms"])):
                reasons.append("TraceIncomplete: kill time disagrees with the receipt or is after the duel horizon")
        if outcome["killer"] not in ROLES or outcome["killer"] == outcome["victim"]:
            reasons.append(f"ExternalKill: the {outcome['victim']} was killed by {outcome['killer'] or 'no contender'}")
        if any(tag == "LD_DEATH_RECEIPT" and row.get("contender") in duelists - {victim} and row.get("t") == str(t_out)
               for tag, row, _ in events):
            reasons.append("TraceIncomplete: simultaneous deaths were reported as a single kill, not a trade")
    elif outcome["kind"] == "trade":
        t_out = t0 + outcome["t_ms"]
        if (outcome["victim"] or outcome["killer"] or not t0 <= t_out <= min(result["ended_at_ms"],
                                                                             t0 + int(params["duel_timeout_ms"]))):
            reasons.append("TraceIncomplete: trade time or outcome identity is inconsistent")
        for victim_role, killer_role in (("subject", "opponent"), ("opponent", "subject")):
            victim, killer = ids[victim_role], ids[killer_role]
            deaths = [row for tag, row, _ in events if tag == "LD_DEATH_RECEIPT" and row.get("contender") == victim
                      and row.get("t") == str(t_out)]
            lethal = [row for tag, row, _ in events if tag == "LD_HIT" and row.get("victim") == victim
                      and row.get("t") == str(t_out) and row.get("lethal") == "1" and row.get("credit") == killer]
            if (len(deaths) != 1 or len(lethal) != 1 or deaths[0].get("killer") != killer
                    or deaths[0].get("life") != lethal[0].get("victim_life")):
                reasons.append(f"TraceIncomplete: the {victim_role} trade death lacks a matching reciprocal lethal hit and receipt")
    elif outcome["kind"] == "timeout":
        t_out = t0 + int(params["duel_timeout_ms"])
        if result["ended_at_ms"] < t_out:
            reasons.append("TraceIncomplete: the Case ended before the duel horizon")
        if outcome["t_ms"] != int(params["duel_timeout_ms"]):
            reasons.append("TraceIncomplete: the timeout disagrees with the duel horizon")
    else:
        reasons.append(f"TraceIncomplete: outcome {outcome['kind']}")
        t_out = int(result["ended_at_ms"])
    samples = breakout_roles(next(arm["plan"] for arm in manifest["design"]["arms"] if arm["id"] == case["arm"]))
    for row in result["contenders"]:
        if not row["progression_valid"] or not row["profile_bound"]:
            reasons.append(f"Setup: the {row['role']} had no seeded identity or evaluation profile")
        if row["supply_xp"] != params["supply_xp"][row["role"]]:
            reasons.append(f"SupplyMismatch: the {row['role']} native supply differs from the plan")
        if row["role"] in samples:
            continue
        if row["supply_xp"] > 0 and row["supply_status"] != "Granted":
            reasons.append(f"SupplyMissing: the {row['role']} supply is {row['supply_status']}")
    supplied = {role: 0 for role in ROLES}
    for tag, fields, _ in events:
        t = int(fields["t"]) if fields.get("t", "").lstrip("-").isdigit() else None
        if tag == "LD_REWARD" and fields.get("contender") in duelists:
            role = roles[fields["contender"]]
            if fields.get("cause") == "dev_fixture":
                supplied[role] += int(fields["xp"])
            elif t is None or t < t_out or (t == t_out and not _is_outcome_kill_reward(fields, outcome, ids, t_out)):
                reasons.append(f"UncontrolledXP: the {role} gained {fields.get('xp')} XP from {fields.get('cause')} "
                               f"at or before the outcome")
        if tag == "LD_HIT" and t is not None and t <= t_out:
            source_in, victim_in = fields.get("src") in duelists, fields.get("victim") in duelists
            if source_in != victim_in:
                reasons.append(f"ExternalInteraction: a hit between a duelist and {fields.get('src_monster') if not source_in else fields.get('victim_monster')}"
                               f" at t={t}")
            out["violations"] += hit_violations(fields)
    for role in ROLES:
        # A breakout sample stands in for its side's supply: the sample sets the level, no dev_fixture XP is granted.
        if supplied[role] != (0 if role in samples else params["supply_xp"][role]):
            reasons.append(f"SupplyMismatch: the {role} received {supplied[role]} dev_fixture XP, planned {params['supply_xp'][role]}")
    plans = {arm["id"]: arm["plan"] for arm in manifest["design"]["arms"]}
    reasons += breakout_problems(events, ids, plans[case["arm"]], {row["role"]: row for row in rows})
    reasons += delivery_problems(ids, plans[case["arm"]], {row["role"]: row for row in rows}, caps)
    reasons += build_problems(events, ids, plans[case["arm"]], {row["role"]: row for row in rows}, t_out, caps)
    reasons += level_card_problems(events, ids, plans[case["arm"]], {row["role"]: row for row in rows},
                                        t_out, caps, params["supply_xp"])
    reasons += operation_problems(events, ids, plans[case["arm"]])
    empowered = params.get("empower", False)
    empower = {role: {"empowers": 0, "delivered": 0, "short": 0, "paid": 0, "hosts": {}, "processors": {}} for role in ROLES}
    for tag, row, _ in events:
        if tag != "LD_EMPOWER" or row.get("src") not in duelists:
            continue
        if not empowered:
            reasons.append("Setup: an LD_EMPOWER line in a run without auto-empower")
            break
        if not row.get("t", "").isdigit() or not t0 <= int(row["t"]) <= t_out + CAST_LAG_MS:
            continue
        side = empower[roles[row["src"]]]
        if row.get("outcome") in EMPOWER_DONE:
            side["empowers"] += 1
            side["paid"] += _hundredths(row.get("paid", "0"))
            for key, value in (("hosts", row.get("host")), ("processors", row.get("processor"))):
                side[key][value] = side[key].get(value, 0) + 1
        elif row.get("outcome") == "prepaid":
            side["delivered"] += 1
        else:
            side["short"] += 1
    if empowered:
        out["facts"]["empower"] = {role: dict(side, paid=side["paid"] / 100) for role, side in empower.items()}
    # A planned host is the authority's accepted host command (LD_EMPOWER_HOST) and the only host that side empowers.
    for role in ROLES:
        planned = plans[case["arm"]][role].get("empower_host")
        # The native profile line names the side's auto-empower (off, auto or the fixed host) when it carries the field.
        needed = "off" if not empowered else planned or params.get("empower_host") or "auto"
        profiles = [row.get("empower") for tag, row, _ in events
                    if tag == "LD_EVAL_PROFILE" and row.get("contender") == ids[role] and "empower" in row]
        if any(value != needed for value in profiles):
            reasons.append(f"Setup: the {role} native profile has empower={profiles[0]}, the run needs {needed}")
        if not planned:
            continue
        hosted = [row.get("host") for tag, row, _ in events if tag == "LD_EMPOWER_HOST" and row.get("src") == ids[role]]
        if hosted != [planned]:
            reasons.append(f"EmpowerHostNotApplied: the {role} host commands are {hosted or 'none'}, planned {planned}")
        other = sorted(set(empower[role]["hosts"]) - {planned})
        if other:
            reasons.append(f"EmpowerHostNotApplied: the {role} empowered {other}, planned {planned}")
    casts = {role: 0 for role in ROLES}
    for tag, row, _ in events:
        if tag == "LD_CAST" and row.get("contender") in duelists:
            if not row.get("t", "").isdigit() or not row.get("added", "").isdigit() or int(row["added"]) < 1:
                reasons.append("TraceIncomplete: LD_CAST has no valid authority time or count")
            # LD_CAST carries the end of the advance that committed the release (at most one 60 FPS advance later).
            elif t0 <= int(row["t"]) <= t_out + CAST_LAG_MS:
                casts[roles[row["contender"]]] += int(row["added"])
    # A duelist's skill hit proves a Q/W/E release; a trace without any LD_CAST then comes from a Host build that predates
    # the cast trace, and its cast counts would be zeros of the wrong shape.
    if not any(tag == "LD_CAST" for tag, _, _ in events) and any(
            tag == "LD_HIT" and row.get("src") in duelists and row.get("via", "").startswith("learned:")
            for tag, row, _ in events):
        reasons.append("TraceIncomplete: duelist skill hits without any LD_CAST line (the Host build predates the cast trace)")
    duel_hits = [int(row["t"]) for tag, row, _ in events if tag == "LD_HIT" and t0 <= int(row["t"]) <= t_out
                 and {row["src"], row["victim"]} == duelists]
    plan = plans[case["arm"]]
    engaging = all((_stance(plan, role) or {}).get("kind", "pursue") in ENGAGING_STANCES for role in ROLES)
    if outcome["kind"] == "timeout" and not duel_hits and engaging:
        reasons.append(f"NoEngagement: the duelists never hit each other before the duel horizon (closest approach "
                       f"{_closest_approach(events, ids, t0, t_out)}; an approach or pathing failure, not a censored fight)")
    elif duel_hits:
        for row in rows:
            knobs = operation_knobs(plan, row["role"])
            engaged_ms = t_out - min(duel_hits)
            # SkipBp holds casts on purpose and ReactionMs delays each one: zero casts can then be the planned play.
            if (row["actives"] and not casts[row["role"]] and not knobs["skip_bp"]
                    and engaged_ms >= NEVER_CAST_GRACE_MS + knobs["reaction_ms"]):
                reasons.append(f"NeverCast: the {row['role']} held {len(row['actives'])} learned "
                               f"active{'s' if len(row['actives']) != 1 else ''} and cast none in "
                               f"{engaged_ms / 1000:g} s of engagement (an AI execution failure; the sample "
                               f"does not exercise its build)")
    if out["violations"]:
        reasons.append("EvidenceViolation: a committed hit contradicts its recorded damage")
    if reasons:
        out.update(status="Invalid", reason="; ".join(dict.fromkeys(reasons)))
        return out
    subject, opponent = ids["subject"], ids["opponent"]
    dealt = taken = 0
    for tag, fields, _ in events:
        if tag != "LD_HIT" or not t0 <= int(fields["t"]) <= t_out:
            continue
        if fields["src"] == subject and fields["victim"] == opponent:
            dealt += _hundredths(fields["hp_lost"])
        elif fields["src"] == opponent and fields["victim"] == subject:
            taken += _hundredths(fields["hp_lost"])
    me = next(row for row in result["contenders"] if row["role"] == "subject")
    score = 0 if outcome["kind"] in ("timeout", "trade") else (1 if outcome["victim"] == "opponent" else -1)
    engaged = min((int(fields["t"]) for tag, fields, _ in events if tag == "LD_HIT" and t0 <= int(fields["t"]) <= t_out
                   and {fields["src"], fields["victim"]} == {subject, opponent}), default=t0)
    out.update(status="Completed", reason="", metrics={
        "duel_score": {"value": score, "censored": outcome["kind"] == "timeout"},
        "damage_dealt_hp": {"value": dealt / 100, "censored": False},
        "damage_taken_hp": {"value": taken / 100, "censored": False},
        "subject_hp_end_bp": {"value": (me["hp_p2"] * 10000 // me["max_hp_p2"]) if me["has_body"] and me["max_hp_p2"] else 0,
                              "censored": False},
        "decision_time_ms": {"value": t_out - t0, "censored": outcome["kind"] == "timeout"},
        "engage_to_kill_ms": {"value": t_out - engaged, "censored": outcome["kind"] == "timeout"},
        "subject_casts": {"value": casts["subject"], "censored": False},
        "opponent_casts": {"value": casts["opponent"], "censored": False},
        "subject_empowers": {"value": empower["subject"]["empowers"], "censored": False},
        "opponent_empowers": {"value": empower["opponent"]["empowers"], "censored": False},
    })
    return out


def _closest_approach(events, ids, t0, t_out):
    """The smallest XY distance between the duelists over their same-time heartbeats, or "unknown" without any."""
    feet = {}
    for tag, fields, _ in events:
        if tag == "LD_HEARTBEAT" and fields.get("contender") in ids.values() and fields.get("t", "").isdigit() \
                and t0 <= int(fields["t"]) <= t_out and re.fullmatch(r"-?[\d.]+,-?[\d.]+,-?[\d.]+", fields.get("pos", "")):
            x, y, _ = (float(part) for part in fields["pos"].split(","))
            feet.setdefault(int(fields["t"]), {})[fields["contender"]] = (x, y)
    gaps = [math.dist(*pair.values()) for pair in feet.values() if len(pair) == 2]
    return f"{min(gaps):.0f} cm" if gaps else "unknown"


def _is_outcome_kill_reward(fields, outcome, ids, t_out):
    """The killer's own reward for the deciding kill, committed at the outcome boundary."""
    pairs = ([(ids[outcome["killer"]], ids[outcome["victim"]])]
             if outcome["kind"] == "kill" and outcome["killer"] in ids and outcome["victim"] in ids
             else [(ids["subject"], ids["opponent"]), (ids["opponent"], ids["subject"])]
             if outcome["kind"] == "trade" else [])
    return (fields.get("t") == str(t_out) and fields.get("cause") == "death" and fields.get("role") == "killer"
            and (fields.get("contender"), fields.get("victim")) in pairs)


def hit_violations(fields):
    """Evidence-contract checks of one LD_HIT: the HP it removed is what the line says it removed."""
    before, _, after = fields.get("hp", "").partition("->")
    try:
        lost, dealt, absorbed = (_hundredths(fields[key]) for key in ("hp_lost", "dmg", "absorbed"))
        drop = _hundredths(before) - _hundredths(after)
    except (KeyError, ValueError):
        return [f"LD_HIT without parsable damage fields at t={fields.get('t')}"]
    out = []
    if lost != drop:
        out.append(f"LD_HIT t={fields.get('t')} hp_lost {lost / 100} != hp {before}->{after}")
    # absorbed is the shield's share of dmg (after resistance); drained, when logged, is the pool's own drop (before it).
    if lost + absorbed > dealt:
        out.append(f"LD_HIT t={fields.get('t')} hp_lost + absorbed exceeds dmg")
    if "drained" in fields:
        try:
            drained = _hundredths(fields["drained"])
        except ValueError:
            return out + [f"LD_HIT without parsable damage fields at t={fields.get('t')}"]
        if drained < absorbed:
            out.append(f"LD_HIT t={fields.get('t')} drained is less than absorbed")
    if (fields.get("lethal") == "1") != (_hundredths(after) == 0):
        out.append(f"LD_HIT t={fields.get('t')} lethal flag disagrees with the remaining HP")
    return out


def decision_sequence(plan):
    """The subject's planned decisions in the order the native policy takes them: its build steps (the opening-rest ones
    come before the field ones)."""
    return [("build", index, step) for index, step in enumerate(_side_build(plan, "subject"))]


def branch_point(design):
    """The first position of the subject's decision sequence where the design's arms differ, or None."""
    sequences = [decision_sequence(arm["plan"]) for arm in design["arms"]]
    for position in range(max((len(row) for row in sequences), default=0)):
        items = [row[position] if position < len(row) else None for row in sequences]
        if any(item != items[0] for item in items[1:]):
            return position
    return None


BUILD_FIELDS = ("t", "kind", "card", "serial", "slot", "points", "unspent", "level", "installed", "target", "stored",
                "forgot", "refunded", "paid", "reclaimed")


def _build_label(record):
    """A short report label of one committed build step."""
    if not record:
        return ""
    parts = [record.get("kind") or "", record.get("card") if record.get("card") not in (None, "-") else ""]
    parts += [f"{key}={record[key]}" for key in ("slot", "points", "target") if record.get(key) not in (None, "-")]
    return " ".join(part for part in parts if part)


def operation_problems(events, ids, plan):
    """A role with any operation knob must show exactly one native profile line carrying the same knobs."""
    reasons = []
    for role in ROLES:
        knobs = operation_knobs(plan, role)
        if knobs == OPERATION_DEFAULTS:
            continue
        lines = [fields for tag, fields, _ in events if tag == "LD_EVAL_PROFILE" and fields.get("contender") == ids[role]]
        # A knob left at its default may be absent from a profile line written before it existed.
        if len(lines) != 1 or any(lines[0].get(key) != str(int(value))
                                  and not (value == OPERATION_DEFAULTS[key] and key not in lines[0])
                                  for key, value in knobs.items()):
            reasons.append(f"Setup: the {role} operation knobs did not reach the native profile")
    return reasons


def facts(case, manifest, result, events, ids):
    build_steps = {role: [] for role in ROLES}
    grants = {role: [] for role in ROLES}
    card_presets = {role: [] for role in ROLES}
    roles = {contender: role for role, contender in ids.items()}
    spawn = {}
    for tag, fields, _ in events:
        role = roles.get(fields.get("contender"))
        if tag == "LD_EVAL_FIELD_SPAWN" and role and role not in spawn:
            spawn[role] = fields.get("pos")
        if not role:
            continue
        if tag == "LD_BUILD" or (tag == "LD_CARD" and fields.get("kind") != "SkipCards"):
            build_steps[role].append({key: fields.get(key) for key in BUILD_FIELDS if key in fields})
        elif tag == "LD_LEVEL_UP":
            grants[role].append({key: fields.get(key) for key in ("t", "level", "card_offers")})
        elif tag == "LD_EVAL_CARD_PRESET":
            card_presets[role].append({key: fields.get(key) for key in ("t", "ticket", "cards")})
    label, prefix = _branch_facts(case, manifest, build_steps, grants)
    fingerprint = hashlib.sha256(json.dumps([spawn],
                                            sort_keys=True).encode("utf-8")).hexdigest()[:16]
    start = int(result["started_at_ms"])
    horizon = min(int(result["ended_at_ms"]), start + int(manifest["scenario"]["parameters"]["duel_timeout_ms"]))
    first_hit = next(({"role": roles[fields["src"]], "t_ms": int(fields["t"]) - start}
                      for tag, fields, _ in events if tag == "LD_HIT" and fields.get("src") in roles
                      and fields.get("victim") in roles and fields.get("t", "").isdigit()
                      and start <= int(fields["t"]) <= horizon and fields.get("hp_lost", "0.00") != "0.00"), None)
    builds = {row["role"]: {"level": row["level"], "unspent_points": row["unspent_points"],
                            "actives": [f"{active['id']}/{active['slot']}" for active in row["actives"]],
                            "stat_points": {stat["id"]: stat["points"] for stat in row["stat_points"]},
                            "cards": [dict(card) for card in row.get("cards", [])]}
              for row in result["contenders"]}
    plan = next((arm["plan"] for arm in manifest["design"]["arms"] if arm["id"] == case.get("arm")), None)
    operation = {role: operation_knobs(plan, role) for role in ROLES} if plan else None
    return {"build_steps": build_steps, "grants": grants,
            "card_presets": card_presets, "builds": builds, "label": label,
            "operation": operation,
            "prefix": prefix, "random_fingerprint": fingerprint, "first_hit": first_hit,
            "spawn": spawn, "outcome": result.get("outcome")}


def _branch_facts(case, manifest, build_steps, grants):
    """The branch label and the comparable prefix: every subject decision before the branch point (committed build steps
    and level-up grants)."""
    design = manifest["design"]
    point = branch_point(design)
    if point is None:
        return "", None

    def at(value):
        return int(value) if isinstance(value, str) and value.isdigit() else None

    # The planned steps' commits (a production delivery into an empty slot replaces nothing and is no step), and everything
    # up to the commit of the decision just before the branch.
    planned = [row for row in build_steps["subject"]
               if not (row.get("kind") == "SetDelivery" and row.get("forgot") in (None, "", "-"))]
    record = planned[point - 1] if 0 < point <= len(planned) else None
    limit = at((record or {}).get("t")) if point else None
    before = [row for row in build_steps["subject"] if limit is not None and at(row["t"]) is not None and at(row["t"]) <= limit]
    mine = next((row[point] for arm in design["arms"] if arm["id"] == case.get("arm")
                 for row in [decision_sequence(arm["plan"])] if point < len(row)), None)
    label = _build_label(planned[mine[1]]) if mine and mine[1] < len(planned) else ""
    granted = [row for row in grants["subject"] if limit is not None and at(row["t"]) is not None and at(row["t"]) <= limit]
    prefix = json.dumps({"builds": before, "grants": granted, "branch": {"position": point}},
                        sort_keys=True, ensure_ascii=False, separators=(",", ":"))
    return label, prefix


def canonical_events(trace_text, result):
    """Discrete authority events up to the Case's end with identities as roles; spatial heartbeat samples apart."""
    names = {contender: role for contender, role in _roles(result).items()}
    others = {}

    def role_of(match):
        value = match.group(0)
        if value in names:
            return names[value]
        others.setdefault(value, f"other{len(others) + 1}")
        return others[value]

    end = int(result.get("ended_at_ms", -1))
    # The match generation counts matches in one editor process; only the Case's own generation becomes relative.
    own_generation = re.compile(rf"\bgeneration={int(result.get('generation', -1))}\b")
    events, spatial, run = [], {}, []

    def flush():
        # Within one tick's run of independent preparation commands, order by contender role; each contender's own
        # commands keep their order. Any other event ends the run, so combat order is never rearranged.
        for role in sorted({who for _, who, _ in run}):
            events.extend(line for _, who, line in run if who == role)
        run.clear()

    for tag, fields, line in parse_trace(trace_text):
        t = int(fields["t"]) if fields.get("t", "").lstrip("-").isdigit() else None
        # LD_CAST carries the end of the advance that committed the release, at most CAST_LAG_MS after it.
        if t is not None and end >= 0 and t > end + (CAST_LAG_MS if tag == "LD_CAST" else 0):
            continue
        if tag in CANONICAL_TAGS:
            line = own_generation.sub("generation=case", GUID.sub(role_of, line))
            if tag in INDEPENDENT_PREPARATION_TAGS and t is not None and "contender" in fields:
                if run and run[0][0] != t:
                    flush()
                run.append((t, GUID.sub(role_of, fields["contender"]), line))
                continue
            flush()
            events.append(line)
        elif tag == "LD_HEARTBEAT" and fields.get("pos", "-") != "-":
            key = f"{GUID.sub(role_of, fields['contender'])}@{t}"
            spatial[key] = tuple(float(part) for part in fields["pos"].split(","))
    flush()
    return events, spatial


def replay_evidence(case, manifest, caps, native_run, runner, result, trace_text):
    """Canonical identity, terminal build/resources and heartbeat resources for a valid replay comparison."""
    problems = identity_problems(native_run, caps)
    run_id = manifest["resolved"]["run_id"]
    if native_run.get("run_id") != run_id or result.get("run_id") != run_id:
        problems.append("the native run or result does not match the planned run identity")
    if not native_run.get("passed"):
        problems.append("the native run did not finish successfully")
    if result.get("status") != "Completed" or result.get("case_id") != case["case_id"] or result.get("seed") != case["seed"]:
        problems.append("the native result is not the completed planned Case and seed")
    run_fields = ("content_root", "product_version", "engine_version", "source_commit", "source_dirty",
                  "fixed_delta_seconds", "seed_derivation")
    identity = {key: native_run.get(key) for key in run_fields}
    if any(identity[key] in (None, "", "-") for key in run_fields) or identity["source_commit"] == "unknown":
        problems.append("the native run is missing build, engine, content or timing identity")
    if isinstance(identity["content_root"], str):
        identity["content_root"] = identity["content_root"].lower()
    if (isinstance(identity["fixed_delta_seconds"], bool) or not isinstance(identity["fixed_delta_seconds"], (int, float))
            or not math.isfinite(identity["fixed_delta_seconds"]) or identity["fixed_delta_seconds"] <= 0):
        problems.append("the native fixed time step is missing or invalid")
    binary = runner.get("binary_digests")
    after = runner.get("binary_digests_after")
    keys = ("editor_sha256", "module_sha256")
    if (not isinstance(binary, dict) or not isinstance(after, dict)
            or any(not isinstance(binary.get(key), str) or not re.fullmatch(r"[0-9a-f]{64}", binary[key]) for key in keys)
            or binary != after):
        problems.append("the editor or game-module binary identity is missing or changed during the run")
    if runner.get("timed_out") or runner.get("exit_code") != 0:
        problems.append("the runner did not exit successfully")
    identity["binary_digests"] = binary
    terminal_fields = ("status", "case_id", "seed", "content_root", "started_at_ms", "ended_at_ms", "outcome")
    contender_fields = ("role", "slot", "contender", "progression_valid", "level", "xp",
                        "unspent_points", "stat_points", "actives", "has_body", "hp_p2", "max_hp_p2",
                        "momentum_p2", "max_momentum_p2", "profile_bound", "profile_phase", "profile_failure", "supply_xp",
                        "supply_status", "planned_steps", "steps_committed", "cards")
    terminal = {key: result.get(key) for key in terminal_fields}
    rows = result.get("contenders")
    if any(key not in result for key in terminal_fields) or not isinstance(rows, list) or len(rows) != len(ROLES):
        problems.append("the terminal Case identity, outcome or contenders are incomplete")
        rows = []
    terminal["contenders"] = {}
    roles = {}
    for row in rows:
        if not isinstance(row, dict) or any(key not in row for key in contender_fields) or row.get("role") not in ROLES:
            problems.append("a terminal contender build or resource field is missing")
            continue
        role = row["role"]
        if role in terminal["contenders"] or not isinstance(row["contender"], str):
            problems.append("the terminal contender identities are ambiguous")
            continue
        terminal["contenders"][role] = {key: row[key] for key in contender_fields}
        roles[row["contender"]] = role
    if set(terminal["contenders"]) != set(ROLES) or len(roles) != len(ROLES):
        problems.append("the terminal state does not identify both duelists")
    resources, positions, seen = [], set(), set()
    end = result.get("ended_at_ms", -1)
    for tag, fields, _ in parse_trace(trace_text):
        if tag != "LD_HEARTBEAT":
            continue
        role = roles.get(fields.get("contender"))
        if not fields.get("t", "").isdigit():
            problems.append("a heartbeat lacks an authority time")
            continue
        t = int(fields["t"])
        if isinstance(end, int) and t > end:
            continue
        if not fields.get("contender"):
            problems.append(f"a heartbeat at {t} lacks an identity")
            continue
        position = fields.get("pos", "-")
        if position != "-":
            try:
                coordinates = tuple(float(part) for part in position.split(","))
            except ValueError:
                coordinates = ()
            if len(coordinates) != 3 or not all(math.isfinite(value) for value in coordinates):
                problems.append(f"a heartbeat at {t} has a malformed position")
            elif role:
                positions.add(role)
        if not role:
            continue
        required = ("phase", "life", "pos", "hp", "momentum", "shield")
        if any(key not in fields for key in required):
            problems.append(f"the {role} heartbeat at {t} lacks resource or position evidence")
            continue
        if (role, t) in seen:
            problems.append(f"the {role} heartbeat at {t} is duplicated")
            continue
        seen.add((role, t))
        for key in ("hp", "momentum"):
            pieces = fields[key].split("/")
            if fields[key] != "-" and (len(pieces) != 2 or any(not P2.fullmatch(piece) for piece in pieces)):
                problems.append(f"the {role} heartbeat at {t} has malformed {key}")
        if fields["shield"] != "-" and not P2.fullmatch(fields["shield"]):
            problems.append(f"the {role} heartbeat at {t} has malformed shield")
        resources.append({"role": role, "t_ms": t, **{key: fields[key] for key in ("phase", "life", "hp", "momentum", "shield")}})
    if {role for role, _ in seen} != set(ROLES) or positions != set(ROLES):
        problems.append("both duelists need heartbeat resource and position evidence")
    return {"identity": identity, "terminal": terminal, "resources": resources, "problems": problems}


def identity_problems(native_run, caps):
    problems = []
    if native_run.get("schema") != NATIVE_RUN_SCHEMA or native_run.get("schema_version") != NATIVE_RESULT_SCHEMA_VERSION:
        problems.append("the native run record has another schema")
    root = native_run.get("content_root")
    if not isinstance(root, str) or root.lower() != caps["content"]["digest"]:
        problems.append(f"the native run loaded catalog {native_run.get('content_root')}, planned {caps['content']['digest']}")
    if not native_run.get("fixed_time_step"):
        problems.append("the native run did not use a fixed time step; its Cases are not replayable")
    if native_run.get("seed_derivation") != SEED_DERIVATION:
        problems.append(f"the native seed derivation {native_run.get('seed_derivation')} is not {SEED_DERIVATION}")
    return problems


def limitations(manifest, caps):
    content = caps["content"]
    out = [
        f"内容为当前运行目录 {content['version']}（{content['abilities']} 个主动技能、{content['stats']} 项属性、"
        f"{content.get('cards', 0)} 张构筑牌）；目录外的机制一律 UnsupportedMechanic，不代表 v0.11 候选内容已被评估。",
        "计划规定每次主动机会选哪个主动（并总是请求立即学会）。没有构筑步骤的一方，学习图纸、加点、选牌与装牌用生产 AI 规则；"
        "有构筑步骤的一方由计划拥有全部构筑命令（主动选择除外），只按顺序发送计划的逐属性加点、指定位置装牌（Y25 带元素）、"
        "卸牌、洗点、学习与替换，生产规则不再为它构筑；它必须花完供给赚到的全部点数。",
        "有构筑步骤的一方跳过全部牌三选一（抽取是随机的）；它的牌只来自计划的 level_cards，供给跨过的每个给牌等级一张，"
        "随野外供给入库。计划要装的牌不在库里、指定主动没出现或 growth 拒绝某一步时，该 Case 判 Invalid（PlanNotReached），"
        "不强塞也不改用别的牌。休息窗口只有供给之前的开局休息，所以替换与洗点以及学习图纸在 duel_site 中是 IllegalDecision。",
        "NPC 购买、单独遗忘、选牌与选择时直接替换不可规划（UnsupportedDecision，附原因）。",
        "对决双方使用同一个固定的 DEV 评估画像：按计划选择与构筑、走到公开地点、只攻击指定对手、不撤退；交战微操是生产 AI 的 Engage。"
        "结果反映固定策略下的机制差异，不代表玩家适应或六类策略画像。",
        "成长由 T=0 的经验供给推动（cause=dev_fixture，经正常奖励复合事务），是计划假设，不证明真实对局中能在同样时间拿到这些经验。",
        "两名 AI 在真实 L_Demo 中移动、寻路与交战（NativeSpatial）；房主是唯一真人，只编排、不参战、不计分；没有拥有连接、网络或渲染证据。",
        "营地、Boss、空投与房主的介入被判为 Invalid 并单列，不计入结果；对决时限须早于第一野外段结束和 Boss 出现。",
        "duel_score 为 0 有两种来源：到时未分胜负（outcome.kind=timeout，删失）或同一权威时刻双方互杀（outcome.kind=trade，"
        "已观测、不删失）；两者都不是输；\"谁先被击倒\" 不是旗杆整局胜利。",
    ]
    if manifest["sample_class"] == "diagnostic":
        out.append("本实验用 DevQueueOffer 预置候选：样本是条件实验（diagnostic），不能估计自然抽到率或全局主动健康。")
    uneven = [arm["id"] for arm in manifest["design"]["arms"]
              if len({bool(arm["plan"][role].get("keep_points_unspent")) for role in ROLES}) > 1]
    if uneven:
        out.append(f"属性点预算不对等（{', '.join(f'`{arm}`' for arm in uneven)}）：一方花完赚到的全部属性点，另一方"
                   "（keep_points_unspent）全部不分配；这些 arm 的结果同时包含属性点预算差与构筑本身，不能单独归因于构筑质变。")
    out.append(f"无效样本不计入结论：双方都是走近交战的架势（pursue/burst）而到时从未互相命中（NoEngagement，接近或寻路"
               f"失败，不是删失，原因里写最近距离）；学会主动的一方在至少 {NEVER_CAST_GRACE_MS / 1000:g} s（另加其 reaction_ms）"
               f"交战中一次未施放（NeverCast，AI 执行失败；设了 skip_bp 的一方不判）。kite/hold/guard 架势到时未交手仍是删失。")
    if manifest["scenario"]["parameters"].get("empower"):
        host = manifest["scenario"]["parameters"].get("empower_host")
        out.append("自动强化是整个房主进程的开关（-LDEmpower）：本次运行所有 Case 都开启，off/on 对照是同一组种子的两次运行，"
                   "不在一次运行内成对。" + (f"双方宿主都被 -LDEmpowerHost={host} 固定。" if host else
                   "宿主由 AI 按“宿主上的牌阶 + 技能分支阶”自选，实际宿主见各 Case facts.empower.hosts。"))
    if manifest["scenario"]["parameters"].get("host_switches"):
        out.append("房主实验开关（" + " ".join(manifest["scenario"]["parameters"]["host_switches"]) + "）作用于整个房主进程，"
                   "所有 Case 都开启；与不带开关的对照是同一组种子的两次运行，不在一次运行内成对。")
    if manifest["sample_class"] == "legal_search":
        out.append("候选由原生抽取按 Case 种子真实抽出，选择按计划规则；搜索频率不是自然出现率。")
    return out


def replay_hint(run_dir, case_id):
    return f"重放：`.\\Scripts\\RunBuildEvaluation.ps1 -ReplayRun \"{run_dir}\" -Case {case_id}`"

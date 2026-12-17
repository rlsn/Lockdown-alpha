"""Strict Demo author projection and file-byte identity; never supplies gameplay defaults."""
from collections import namedtuple
from collections.abc import Mapping
from dataclasses import dataclass
from decimal import Decimal, DecimalException
from fractions import Fraction
import hashlib
from copy import deepcopy
import json
from pathlib import Path
import re
from types import MappingProxyType

from CatalogTools import encode, native_ids


ROOT = Path(__file__).resolve().parents[1]
SOURCE = Path("SourceData", "Demo")
CONTENT_SOURCE = SOURCE / "content.json"
SCHEMA_SOURCE = SOURCE / "content.schema.json"
IDS_SOURCE = SOURCE / "native_ids.json"
NATIVE_IDS = Path("Source", "Lockdown", "Public", "Development", "LDDemoContentIds.h")
DATA = Path("Content", "Lockdown", "Data", "Demo")
CONTENT_OUTPUT = DATA / "demo_content.json"
MANIFEST_OUTPUT = DATA / "manifest.json"
CONTENT_CONTRACT = Path("Source", "Lockdown", "Private", "Development", "LDDemoContentContract.h")
WORLD_OUTPUT = DATA / "world.json"
WORLD_CONTRACT = Path("Source", "Lockdown", "Private", "World", "LDDemoWorldContract.h")
OUTPUT_PATHS = (CONTENT_OUTPUT, CONTENT_CONTRACT, MANIFEST_OUTPUT)
AUTHOR_INPUT_PATHS = (CONTENT_SOURCE, SCHEMA_SOURCE, IDS_SOURCE, NATIVE_IDS)
WORLD_SOURCE = Path("SourceData", "World", "demo_world.json")
WORLD_SCHEMA_SOURCE = Path("SourceData", "World", "demo_world.schema.json")
INPUT_PATHS = (*AUTHOR_INPUT_PATHS, WORLD_SOURCE, WORLD_SCHEMA_SOURCE, WORLD_OUTPUT, WORLD_CONTRACT)
SCHEMA_VERSION = 10
HANDLER_REVISION = 18
PROJECTION_REVISION = 12
NATIVE_IDS_SCHEMA_VERSION = 2
INT64_MAX = (1 << 63) - 1
INT64_MIN = -(1 << 63)
MAX_JSON_BYTES = 8 * 1024 * 1024
ID_PATTERN = re.compile(r"[a-z][a-z0-9_]{0,62}")
HEX_PATTERN = re.compile(r"[0-9a-f]{64}")
NATIVE_ENUMS = {
    "character": "ELDDemoCharacterId", "abilities": "ELDDemoAbilityId",
    "stats": "ELDDemoStatId", "cards": "ELDDemoCardId",
    "monsters": "ELDDemoMonsterId", "statuses": "ELDDemoStatusId",
    "effect_ops": "ELDDemoEffectOp",
}
# Inclusive native numbers that are never reused (#198 retires the passives, cower, attribute cards, their statuses and
# unused ops; #287 P2 retires the components 1-63 below the cards; P4 retires the grievous status and operation and the
# projectile zone; modular skill crafting retires the fixed actives and the operations only they used).
RETIRED_RANGES = {"abilities": [[0, 136]], "stats": [[0, 26]], "cards": [[0, 199], [201, 202], [205, 205], [207, 211], [213, 218], [220, 223], [226, 227], [229, 231], [233, 234], [236, 243], [245, 247], [251, 252], [255, 256], [259, 267], [269, 271], [273, 274], [276, 279], [281, 290], [293, 296], [298, 298], [300, 302], [304, 305], [314, 315], [322, 322], [338, 339], [341, 341], [344, 349], [351, 351], [356, 356], [364, 364], [368, 368], [370, 370], [374, 374], [379, 379], [382, 382], [384, 385], [392, 392], [398, 398], [400, 400], [404, 404], [407, 407], [414, 414]],
                  "statuses": [[7, 8], [11, 11], [15, 19], [21, 24], [28, 29], [33, 33]],
                  "effect_ops": [[3, 6], [9, 11], [13, 13], [15, 20], [23, 23], [25, 30], [32, 36], [38, 39], [41, 49], [51, 51], [53, 53], [55, 69], [72, 76], [78, 78], [80, 80], [82, 89], [93, 93], [95, 96], [100, 100], [102, 102], [104, 104], [120, 137], [139, 145], [147, 152], [154, 155], [159, 163], [165, 171], [174, 175], [178, 183], [185, 195], [214, 214], [225, 225], [235, 237], [252, 252], [254, 254], [256, 262], [269, 269], [274, 275], [282, 282], [285, 285], [292, 292], [297, 297], [299, 299], [302, 302], [306, 306], [314, 314], [316, 317], [328, 328], [330, 330]]}
# #97: the camp difficulty tiers (Low < Mid < High < Upper < Elite < Ancient), three species each; the Boss is its own
# block.
CAMP_TIERS = frozenset(("Low", "Mid", "High", "Upper", "Elite", "Ancient"))
# The effect op registry (docs/systems/SKILL_ARCHITECTURE.md, stage 5) is the one list of operations and what may carry them:
# one row per op, one per line, read here for its name, flags and deliveries.
EFFECT_OP_REGISTRY = Path("Source", "Lockdown", "Private", "Combat", "LDEffectOps.cpp")


def effect_op_rows(root=ROOT):
    """Every effect operation's registry row by data name: Flags (LDEffectOps::EFlag names) and, where the row names them,
    Deliveries (the ELDDemoTargetMode names whose host delivers the payload; every crafted delivery otherwise)."""
    text = (Path(root) / EFFECT_OP_REGISTRY).read_text(encoding="utf-8-sig")
    rows = {}
    for line in re.findall(r"^\s*\{(\.Op=Op::\w+, \.Name=.*)\},\s*$", text, re.MULTILINE):
        fields = dict(part.removeprefix(".").split("=", 1) for part in line.split(", "))
        name = re.fullmatch(r'TEXT\("([a-z0-9_]+)"\)', fields["Name"])
        if name is None or name[1] in rows:
            raise RuntimeError(f"{EFFECT_OP_REGISTRY}: unreadable or repeated row {line}")
        row = {"Flags": frozenset(fields.get("Flags", "0").split("|")) - {"0"}}
        if "Deliveries" in fields:
            row["Deliveries"] = frozenset(re.findall(r"M\((\w+)\)", fields["Deliveries"]))
        rows[name[1]] = MappingProxyType(row)
    if not rows:
        raise RuntimeError(f"{EFFECT_OP_REGISTRY}: no rows")
    return MappingProxyType(rows)


EFFECT_OP_ROWS = effect_op_rows()
EFFECT_OP_FLAGS = MappingProxyType({name: row["Flags"] for name, row in EFFECT_OP_ROWS.items()})


# An effect op's data field (LDEffectOps::FFieldRow): its JSON key, kind (LDEffectOps::EFieldKind: the content.schema.json
# definition it takes), whether it may be absent, its bounds in stored units and the FLDDemoEffectDefinition member it fills.
EffectField = namedtuple("EffectField", "key unit optional min max member")
# Each fixed kind's JSON unit and stored key; each rational kind's JSON unit.
FIXED_FIELD_UNITS = MappingProxyType({"Points": ("points", "p2"), "Hp": ("hp", "p2"), "Momentum": ("momentum", "p2"),
                                      "Probability": ("ratio", "bp"), "Multiplier": ("ratio", "bp"),
                                      "Sec": ("ms", "ms"), "PositiveSec": ("ms", "ms")})
RATIONAL_FIELD_UNITS = MappingProxyType({"Cm": "cm", "Speed": "cm/s", "Angle": "degrees", "AttackRate": "attacks/s"})
FIELD_UNITS = frozenset((*FIXED_FIELD_UNITS, *RATIONAL_FIELD_UNITS, "Count", "Flag"))


def effect_field_rows(root=ROOT):
    """The registry's field rows by op data name, in read order: every op without CustomFields has an entry (empty when it
    has no data fields); a CustomFields op has none (its fields are read by its own importer hook)."""
    text = (Path(root) / EFFECT_OP_REGISTRY).read_text(encoding="utf-8-sig")
    names = dict(re.findall(r'\{\.Op=Op::(\w+), \.Name=TEXT\("([a-z0-9_]+)"\)', text))
    rows = {names[op]: [] for op, flags in re.findall(r"\{\.Op=Op::(\w+), \.Name=[^,]+, \.Flags=([^,}]+)", text)
            if "CustomFields" not in flags.split("|")}
    for line in re.findall(r"^\s*\{(\.Op=Op::\w+, \.Key=.*)\},\s*$", text, re.MULTILINE):
        fields = dict(part.removeprefix(".").split("=", 1) for part in line.split(", "))
        op = names.get(fields["Op"].removeprefix("Op::"))
        key = re.fullmatch(r'TEXT\("([a-z0-9_]+)"\)', fields["Key"])
        member = [value.removeprefix("&D::") for kind, value in fields.items() if kind in ("Fixed", "Rational", "Int", "Bool")]
        if op not in rows or key is None or fields["Unit"] not in FIELD_UNITS or len(member) != 1 \
                or any(row.key == key[1] for row in rows[op]):
            raise RuntimeError(f"{EFFECT_OP_REGISTRY}: unreadable, misplaced or repeated field row {line}")
        rows[op].append(EffectField(key[1], fields["Unit"], fields.get("bOptional") == "true", int(fields.get("Min", 0)),
                                    int(fields["Max"]) if "Max" in fields else INT64_MAX, member[0]))
    return MappingProxyType({op: tuple(fields) for op, fields in rows.items()})


EFFECT_FIELDS = effect_field_rows()


def ops_with(flag):
    return frozenset(name for name, flags in EFFECT_OP_FLAGS.items() if flag in flags)


# Every operation the importer accepts: the crafted deliveries' own operations (dash: the innate D dash's move, which the
# importer projects character.dash onto), the build cards' payloads in their active form and the card operations.
EFFECT_OPS = frozenset(EFFECT_OP_FLAGS)
# Card operations (issue #287 spec §7); burn, breach and empower_basic also have an active form.
CARD_ONLY_OPS = ops_with("CardOnly")
# Camp cards: body cards a monster may carry. Their operations read only the holder's hits, HP and final stats, which a camp
# member has; momentum, combo, dash, skill, growth and milestone operations are contender-only (LDCombatLife.cpp
# PrepareCampMemberBody).
CAMP_CARD_OPS = frozenset(("last_stand", "lifesteal", "element_aura", "thorns", "iron_hedgehog", "idle_charge", "eagle_stance",
                           "focus_attack_speed", "chase_steal"))
# A build card installs on a crafted delivery: its payload operations are authored in their active form (LDSkillCraft folds
# them into the release), its modifiers change or answer the skill (their skill-card handlers: reshape,
# health cost, lifesteal, repeats, marks, hit and cast triggers, growth), and craft_cost names the flat costs it adds.
BUILD_PAYLOAD_OPS = ops_with("BuildPayload")
BUILD_MODIFIER_OPS = ops_with("BuildModifier")
# The operations a card of each form may carry: a passive (body) card the holder, its basic attack and its innate D dash; a
# build card its crafted host. The skill, dash and medal forms are retired and carry nothing.
FORM_OPS = {
    "skill": frozenset(),
    "dash": frozenset(),
    "body": ops_with("Body"),
    "medal": frozenset(),
    "build": BUILD_PAYLOAD_OPS | BUILD_MODIFIER_OPS,
}
# A build card's riders ride the release's native damaging hits, so the card carries that damage itself.
BUILD_RIDER_OPS = frozenset(("momentum_gain", "momentum_steal", "dash_back", "skill_lifesteal", "swap"))
CARD_FORMS = ("skill", "dash", "body", "medal", "build")
# The terms a build card may require of its host (ELDSkillClause bit order); a host has one when its delivery blank or any
# installed card provides it (LDSkillCraft::Clauses).
SKILL_CLAUSES = ("damage", "displace", "hard_control", "slow", "element", "zone", "bag", "trap", "creation", "projectile",
                 "shield", "self_move", "burn", "self_gain", "anchor", "flies")
CARD_TYPES = ("trigger", "modify", "convert", "grow", "element")
# Spec §6.3 vocabulary keys in bit order (ELDCardVocab).
CARD_VOCAB = ("basic_hit", "combo3", "skill_hit", "skill_cast", "reaction", "element", "dash", "dash_contact",
              "knockback", "wall_impact", "shield", "shield_break", "controlled", "control", "damaged",
              "low_hp", "kill", "idle", "ground", "heal", "momentum", "attack_speed", "move_speed", "crit", "armor", "max_hp",
              "area", "range")
# Content element names (electric is the shock element); Y25's aura may name any.
ELEMENTS = ("fire", "water", "electric", "chill", "rot")
AURA_ELEMENTS = ("fire", "water", "electric", "chill", "rot")
# The operations that act on the element the player chooses when the card goes in (choose_element).
CHOSEN_ELEMENT_OPS = frozenset(("element_aura", "ground_mark"))
# Effects delivered to each hit target; on Self they need self_area to name their targets.
HOSTILE_OPS = frozenset(("damage", "slow"))
# Elements an active attaches to the bodies it hits (#198 CONTENT_AND_BALANCE §4.4).
ELEMENT_OPS = frozenset(("wet", "electrify", "chill", "rot"))
# Effects a self area delivers to the bodies it names.
AREA_HIT_OPS = frozenset((*HOSTILE_OPS, "stun", "knockback", "breach", "burn", *ELEMENT_OPS))
# The payloads that give a zone a reason to exist.
ZONE_PAYLOAD_OPS = frozenset(("zone_slow", "zone_damage", "zone_burn", "zone_wet"))
# Temporary and conditional bonuses never change resource maxima, so no current-resource conversion is needed.
# Every bonus stat name; a card placeholder may read one stat of its effect.
STAT_FIELDS = frozenset(("ADFlat", "APFlat", "MaxHPFlat", "ResistFlat", "CooldownHasteFlat",
                         "AttackRangeCmFlat", "AttackSpeedBonusRatio", "MoveSpeedBonusRatio", "CritChanceBonusRatio",
                         "ADBonusRatio", "HPRegenFlat", "APBonusRatio", "MomentumRegenFlat"))
# #198 outer flow: three timed field segments precede the final field (FLDTimelineParameters::TimedSegments). Map build
# reward targets (airdrops, Boss, camp markers) live only inside them.
TIMED_FIELD_SEGMENTS = 3
# Display text shares one character contract with the native importer. Invisible, control,
# bidirectional and astral characters are refused; braces are reserved by FText formatting.
DISPLAY_TEXT_FORBIDDEN = re.compile(
    "[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff{}\ud800-\udfff\U00010000-\U0010ffff]")
DISPLAY_TEXT_EDGE = frozenset((" ", "\u3000"))
# Numbers shown to players come from typed fields, never from description prose.
DISPLAY_DESCRIPTION_DIGIT = re.compile("[0-9\uff10-\uff19]")
# P3-D: a card's optional foot line and hover supplementary line.
CARD_SUPPLEMENT_FIELDS = ("foot_text", "detail_text")


class ContentError(ValueError):
    def __init__(self, code, path, detail):
        self.code = code
        self.path = str(path)
        self.detail = detail
        super().__init__(f"{code}: {path}: {detail}")

    def __reduce__(self):
        # Keeps the error intact when it crosses a process boundary (parallel fixture export).
        return type(self), (self.code, self.path, self.detail)


def require(condition, code, path, detail):
    if not condition:
        raise ContentError(code, path, detail)


def sha256(raw):
    return hashlib.sha256(raw).hexdigest()


def read_bytes(root, relative):
    path = Path(root) / relative
    require(path.is_file(), "MissingInput", relative, "required file is absent; no legacy fallback")
    return path.read_bytes()


def parse_json(raw, label):
    require(type(raw) is bytes and len(raw) <= MAX_JSON_BYTES,
            "InvalidJSON", label, "expected bounded UTF-8 bytes")

    def pairs(entries):
        result = {}
        for key, value in entries:
            require(key not in result, "DuplicateKey", label, f"duplicate object key {key!r}")
            result[key] = value
        return result

    def constant(token):
        raise ContentError("NonFinite", label, f"non-finite JSON constant {token}")

    try:
        return json.loads(raw.decode("utf-8"), object_pairs_hook=pairs,
                          parse_float=Decimal, parse_int=int, parse_constant=constant)
    except ContentError:
        raise
    except (ValueError, DecimalException, RecursionError) as error:
        raise ContentError("InvalidJSON", label, str(error)) from error


def integer(value, path, minimum=0, maximum=INT64_MAX):
    require(type(value) is int, "IntegerType", path, "expected an integer, not bool or decimal")
    require(minimum <= value <= maximum, "NumericOverflow", path, "integer outside declared range")
    return value


def checked_add(left, right, path):
    return integer(left + right, path, INT64_MIN)


def checked_mul(left, right, path):
    return integer(left * right, path, INT64_MIN)


def decimal_parts(value, path):
    require(type(value) in (int, Decimal), "NumericType", path,
            "expected raw JSON integer/Decimal; binary float and bool are not accepted")
    value = Decimal(value) if type(value) is int else value
    require(value.is_finite(), "NonFinite", path, "number must be finite")
    sign, digits, exponent = value.as_tuple()
    if not any(digits):
        return 0, 0
    digits = list(digits)
    while digits[-1] == 0:
        digits.pop()
        exponent += 1
    # Any terminating decimal representable as an int64 pair fits this budget.
    require(len(digits) <= 128 and -128 <= exponent <= 128,
            "NumericOverflow", path, "decimal cannot fit the bounded native representation")
    coefficient = int("".join(str(digit) for digit in digits))
    return -coefficient if sign else coefficient, exponent


def fixed(value, places, path):
    coefficient, exponent = decimal_parts(value, path)
    exponent += places
    require(exponent >= 0 or coefficient == 0, "PrecisionLoss", path,
            f"value is not exactly representable with {places} decimal places")
    if coefficient == 0:
        return 0
    require(len(str(abs(coefficient))) + exponent <= 19, "NumericOverflow", path,
            "scaled value exceeds int64")
    return integer(coefficient * 10 ** exponent, path, INT64_MIN)


def rational(value, path):
    coefficient, exponent = decimal_parts(value, path)
    result = (Fraction(coefficient * 10 ** exponent) if exponent >= 0
              else Fraction(coefficient, 10 ** -exponent))
    integer(result.numerator, path, INT64_MIN)
    integer(result.denominator, path, 1)
    return result


def canonical(value):
    if isinstance(value, Mapping):
        return {key: canonical(value[key]) for key in sorted(value)}
    if isinstance(value, (tuple, list)):
        return [canonical(child) for child in value]
    return value


def freeze(value):
    if isinstance(value, dict):
        return MappingProxyType({key: freeze(child) for key, child in value.items()})
    if isinstance(value, list):
        return tuple(freeze(child) for child in value)
    return value


def exact_equal(left, right):
    if type(left) is not type(right):
        return False
    if isinstance(left, list):
        return len(left) == len(right) and all(exact_equal(a, b) for a, b in zip(left, right))
    if isinstance(left, dict):
        return left.keys() == right.keys() and all(exact_equal(left[k], right[k]) for k in left)
    return left == right


SCHEMA_KEYS = frozenset(("$schema", "$defs", "$ref", "title", "description", "type", "const",
                         "enum", "oneOf", "properties", "required", "additionalProperties",
                         "items", "minItems", "maxItems", "minLength", "maxLength", "pattern",
                         "minimum", "maximum", "exclusiveMinimum", "minProperties", "x-quantity"))
QUANTITY_UNITS = {
    "P2": frozenset(("hp", "momentum", "points")), "R4": frozenset(("ratio",)), "Sec": frozenset(("s",)),
    "Rational": frozenset(("cm", "cm/s", "attacks/s", "hp/s", "momentum/s", "degrees")),
}


class AuthorSchema:
    """Closed schema subset with exact numbers and explicit quantity projection."""
    def __init__(self, schema):
        self.schema = schema
        self._inspect(schema, "schema", ())

    def _resolve(self, reference, path):
        require(type(reference) is str and reference.startswith("#/$defs/")
                and reference.count("/") == 2, "InvalidSchema", path, "only local definition references")
        name = reference[len("#/$defs/"):]
        require(name in self.schema.get("$defs", {}), "InvalidSchema", path, "unknown schema reference")
        return self.schema["$defs"][name]

    def _inspect(self, node, path, references):
        require(type(node) is dict and set(node) <= SCHEMA_KEYS,
                "InvalidSchema", path, "unsupported schema keyword or node")
        for group in ("$defs", "properties"):
            require(type(node.get(group, {})) is dict, "InvalidSchema", path, f"{group} must be an object")
            require(all(type(child) is dict for child in node.get(group, {}).values()),
                    "InvalidSchema", path, f"{group} contains a non-schema value")
        for key in ("required", "enum", "oneOf"):
            if key in node:
                require(type(node[key]) is list, "InvalidSchema", path, f"{key} must be an array")
        if "required" in node:
            require(all(type(key) is str for key in node["required"])
                    and len(set(node["required"])) == len(node["required"]),
                    "InvalidSchema", path, "invalid or duplicate required field")
        for key in ("minItems", "maxItems", "minLength", "maxLength", "minProperties"):
            if key in node:
                require(type(node[key]) is int and 0 <= node[key] <= INT64_MAX,
                        "InvalidSchema", path, f"{key} must be a nonnegative bounded integer")
        for key in ("minimum", "maximum", "exclusiveMinimum"):
            if key in node:
                require(type(node[key]) in (int, Decimal)
                        and (type(node[key]) is int or node[key].is_finite()),
                        "InvalidSchema", path, f"{key} must be finite numeric data")
        if "type" in node:
            require(node["type"] in ("object", "array", "string", "integer", "number", "boolean", "null"),
                    "InvalidSchema", path, "unsupported schema type")
        if "oneOf" in node or "enum" in node:
            require(node.get("oneOf", node.get("enum")), "InvalidSchema", path, "empty variant/enum")
        if "pattern" in node:
            require(type(node["pattern"]) is str, "InvalidSchema", path, "pattern must be a string")
            try:
                re.compile(node["pattern"])
            except re.error as error:
                raise ContentError("InvalidSchema", path, "invalid regular expression") from error
        if "$ref" in node:
            require(set(node) == {"$ref"} and node["$ref"] not in references,
                    "InvalidSchema", path, "reference siblings or recursive schema")
            self._inspect(self._resolve(node["$ref"], path), path, references + (node["$ref"],))
        if "x-quantity" in node:
            require(type(node["x-quantity"]) is str and node["x-quantity"] in QUANTITY_UNITS
                    and node.get("type") == "object"
                    and set(node.get("properties", {})) == {"unit", "value"}
                    and set(node.get("required", [])) == {"unit", "value"}
                    and node.get("additionalProperties") is False,
                    "InvalidSchema", path, "invalid quantity contract")
            require(type(node["properties"]["unit"].get("const")) is str
                    and node["properties"]["unit"]["const"] in QUANTITY_UNITS[node["x-quantity"]]
                    and node["properties"]["value"].get("type") == "number",
                    "InvalidSchema", path, "unsupported unit or numeric quantity type")
        if node.get("type") == "object":
            require(node.get("additionalProperties") is False, "InvalidSchema", path,
                    "author objects must reject undeclared fields")
            require(set(node.get("required", [])) <= set(node.get("properties", {})),
                    "InvalidSchema", path, "unknown required field")
        for group in ("$defs", "properties"):
            for key, child in node.get(group, {}).items():
                self._inspect(child, f"{path}.{key}", references)
        if "items" in node:
            self._inspect(node["items"], path + "[]", references)
        for index, child in enumerate(node.get("oneOf", [])):
            self._inspect(child, f"{path}.oneOf[{index}]", references)

    def validate(self, value, node=None, path="content"):
        node = self.schema if node is None else node
        if "$ref" in node:
            return self.validate(value, self._resolve(node["$ref"], path), path)
        types = {
            "object": lambda x: type(x) is dict, "array": lambda x: type(x) is list,
            "string": lambda x: type(x) is str, "integer": lambda x: type(x) is int,
            "number": lambda x: type(x) in (int, Decimal),
            "boolean": lambda x: type(x) is bool, "null": lambda x: x is None,
        }
        if "type" in node:
            require(node["type"] in types, "InvalidSchema", path, "unsupported type")
            require(types[node["type"]](value), "SchemaType", path, f"expected {node['type']}")
        if "const" in node:
            require(exact_equal(value, node["const"]), "SchemaConstant", path, "wrong constant or type")
        if "enum" in node:
            require(any(exact_equal(value, choice) for choice in node["enum"]),
                    "UnknownEnum", path, f"unsupported value {value!r}")
        if "oneOf" in node:
            matches, errors = [], []
            for branch in node["oneOf"]:
                try:
                    self.validate(value, branch, path)
                    matches.append(branch)
                except ContentError as error:
                    errors.append(str(error))
            require(len(matches) == 1, "SchemaVariant", path,
                    "expected exactly one typed variant; " + " | ".join(errors))
        if type(value) is dict:
            properties = node.get("properties", {})
            if "properties" in node:
                require(set(node.get("required", [])) <= set(value), "MissingField", path,
                        f"missing {sorted(set(node.get('required', [])) - set(value))}")
                require(set(value) <= set(properties), "UnknownField", path,
                        f"unexpected {sorted(set(value) - set(properties))}")
                for key, child in value.items():
                    self.validate(child, properties[key], f"{path}.{key}")
            require(len(value) >= node.get("minProperties", 0), "EmptyDefinition", path, "empty object")
        if type(value) is list:
            require(node.get("minItems", 0) <= len(value) <= node.get("maxItems", INT64_MAX),
                    "ArrayLength", path, "wrong array length")
            if "items" in node:
                for index, child in enumerate(value):
                    self.validate(child, node["items"], f"{path}[{index}]")
        if type(value) is str:
            require(node.get("minLength", 0) <= len(value) <= node.get("maxLength", INT64_MAX),
                    "StringLength", path, "wrong string length")
            require("pattern" not in node or re.fullmatch(node["pattern"], value) is not None,
                    "InvalidString", path, "invalid identifier or text")
            try:
                value.encode("utf-8")
            except UnicodeEncodeError as error:
                raise ContentError("InvalidString", path, "invalid UTF-8 scalar") from error
        if type(value) in (int, Decimal):
            require(type(value) is int or value.is_finite(), "NonFinite", path, "number must be finite")
            require("minimum" not in node or value >= node["minimum"], "NumericDomain", path, "below minimum")
            require("maximum" not in node or value <= node["maximum"], "NumericOverflow", path, "above maximum")
            require("exclusiveMinimum" not in node or value > node["exclusiveMinimum"],
                    "NumericDomain", path, "must be positive")
        if "x-quantity" in node:
            self._quantity(value, node["x-quantity"], path)

    @staticmethod
    def _quantity(value, storage, path):
        raw = value["value"]
        if storage == "Rational":
            fraction = rational(raw, path)
            return {"unit": value["unit"], "numerator": fraction.numerator, "denominator": fraction.denominator}
        places, key = {"P2": (2, "p2"), "R4": (4, "bp"), "Sec": (3, "ms")}[storage]
        return {"unit": "ms" if storage == "Sec" else value["unit"], key: fixed(raw, places, path)}

    def project(self, value, node=None, path="content", fields=None):
        node = self.schema if node is None else node
        fields = {} if fields is None else fields
        if "$ref" in node:
            return self.project(value, self._resolve(node["$ref"], path), path, fields)
        if "oneOf" in node:
            for branch in node["oneOf"]:
                try:
                    self.validate(value, branch, path)
                except ContentError:
                    continue
                return self.project(value, branch, path, fields)
            raise ContentError("SchemaVariant", path, "unvalidated variant")
        if "x-quantity" in node:
            result = self._quantity(value, node["x-quantity"], path)
            fields[path + ".unit"] = (path + ".unit",)
            fields[path + ".value"] = tuple(path + "." + key for key in result if key != "unit")
            return result
        if type(value) is dict:
            return {key: self.project(child, node["properties"][key], f"{path}.{key}", fields)
                    for key, child in value.items()}
        if type(value) is list:
            return [self.project(child, node.get("items", {}), f"{path}[{index}]", fields)
                    for index, child in enumerate(value)]
        require(type(value) is not Decimal, "UnprojectedNumber", path, "number has no typed storage")
        if type(value) is int:
            integer(value, path, INT64_MIN)
        fields[path] = (path,)
        return value


def keys(value, expected, path):
    require(isinstance(value, Mapping) and set(value) == set(expected), "ObjectShape", path,
            f"expected fields {sorted(expected)}")


def definition_id(value, path):
    require(type(value) is str and ID_PATTERN.fullmatch(value) is not None,
            "InvalidId", path, "expected canonical lowercase ASCII, at most 63 bytes")
    return value


def rows_by_id(rows, path, key="id"):
    result = {}
    for row in rows:
        identity = definition_id(row[key], path)
        require(identity not in result, "DuplicateId", path, f"duplicate {identity}")
        result[identity] = row
    return result


def validate_native_ids(root, value):
    keys(value, {"schema_version", "retired_ranges", *NATIVE_ENUMS}, IDS_SOURCE)
    integer(value["schema_version"], IDS_SOURCE, NATIVE_IDS_SCHEMA_VERSION, NATIVE_IDS_SCHEMA_VERSION)
    require(exact_equal(value["retired_ranges"], RETIRED_RANGES),
            "RetiredId", IDS_SOURCE, "occupied legacy ranges must remain reserved")
    for section, enum_name in NATIVE_ENUMS.items():
        mapping = value[section]
        require(type(mapping) is dict and mapping, "NativeId", section, "missing ID mapping")
        for name, number in mapping.items():
            definition_id(name, section)
            integer(number, name, 0, 65535 if section in ("cards", "effect_ops") else 255)
        require(len(set(mapping.values())) == len(mapping), "DuplicateId", section, "duplicate native number")
        declared = native_ids(root, NATIVE_IDS, enum_name)
        expected = {re.sub(r"(?<!^)(?=[A-Z])", "_", name).lower(): number for name, number in declared.items()}
        require(mapping == expected, "NativeId", section, "renumbered, unknown or unmapped native definition")
        retired = value["retired_ranges"].get(section, [])
        require(not any(first <= number <= last for number in mapping.values() for first, last in retired),
                "RetiredId", section, "cannot reuse a retired identity")
    require(set(value["effect_ops"]) == EFFECT_OPS, "MissingHandler", IDS_SOURCE,
            "effect projection handlers and native operation contract differ")


def quantity(value):
    if "p2" in value:
        return Fraction(value["p2"], 100)
    if "bp" in value:
        return Fraction(value["bp"], 10000)
    if "ms" in value:
        return Fraction(value["ms"], 1000)
    return Fraction(value["numerator"], value["denominator"])


def ceil_fraction(value, path):
    return integer(-(-value.numerator // value.denominator), path)


def validate_integer_tree(value, path):
    if type(value) is dict:
        for key, child in value.items():
            require(type(key) is str, "WireShape", path, "object key is not a string")
            validate_integer_tree(child, f"{path}.{key}")
    elif type(value) is list:
        for index, child in enumerate(value):
            validate_integer_tree(child, f"{path}[{index}]")
    elif type(value) is int:
        integer(value, path, INT64_MIN)
    else:
        require(value is None or type(value) in (str, bool), "WireShape", path,
                "wire tree must not contain floating-point/Decimal values")


def _effect_set(effects, path):
    operations = [effect["op"] for effect in effects]
    # A card may scale several terms of its host (one stat_scale row per term); every other operation appears once.
    keys = [(effect["op"], effect["term"]) if effect["op"] == "stat_scale" else effect["op"] for effect in effects]
    require(len(set(keys)) == len(keys), "DuplicateEffect", path, "repeated operation")
    require(set(operations) <= EFFECT_OPS, "MissingHandler", path, "unsupported effect operation")
    return frozenset(operations)


def _validate_effect_fields(effect, path):
    """The bounds of an op's registry field rows (EFFECT_FIELDS), on the projected effect: the importer refuses the same
    values. Checked after every rule with its own code, so this only catches what nothing else names."""
    for field in EFFECT_FIELDS.get(effect["op"], ()):
        if field.key not in effect:
            continue
        value = effect[field.key]
        if field.unit in FIXED_FIELD_UNITS:
            amount = value[FIXED_FIELD_UNITS[field.unit][1]]
        elif field.unit == "Count":
            amount = value
        elif field.unit in RATIONAL_FIELD_UNITS:
            require(value["numerator"] > 0, "NumericDomain", path, f"{effect['op']}.{field.key} must be positive")
            continue
        else:
            continue
        require(field.min <= amount <= field.max, "NumericDomain", path,
                f"{effect['op']}.{field.key} outside [{field.min}, {field.max}]")


def _positive_stats(stats, path):
    require(stats and all(quantity(value) > 0 for value in stats.values()),
            "IneffectiveChoice", path, "every declared stat bonus must be positive")


# Positive-magnitude fields of the #112 handlers: at least one of each group must be positive.
_NEW_OP_MAGNITUDES = {
    "zone_damage": ("base", "ad_ratio", "ap_ratio"), "knockback": ("distance",), "zone": ("radius",), "zone_slow": ("ratio",),
    "heal": ("base", "ap_ratio", "max_hp_ratio"),
}


# #147 optional terms that only come in pairs (the native importer refuses the same shapes).
_PAIRED_FIELDS = {
    "heal": (("first_ratio", "window"),),
    "triggered_shield": (("burst_ratio", "burst_radius"),),
}


def _validate_new_effect(effect, path):
    for pair in _PAIRED_FIELDS.get(effect["op"], ()):
        require(all(key in effect for key in pair) or not any(key in effect for key in pair), "ObjectShape", path,
                f"{effect['op']} needs {' and '.join(pair)} together")
    fields = _NEW_OP_MAGNITUDES.get(effect["op"])
    if fields is not None:
        require(any(quantity(effect[key]) > 0 for key in fields), "IneffectiveEffect", path,
                f"{effect['op']} has neither magnitude nor scaling")
    if effect["op"] == "zone_slow":
        require(quantity(effect["ratio"]) < 1, "NumericDomain", path, "a slow must keep something")
    if effect["op"] == "zone":
        require(effect["delay"]["ms"] + effect["interval"]["ms"] * (effect["count"] - 1) <= effect["duration"]["ms"],
                "InvalidTiming", path, "zone pulses must fall inside its duration")
    if effect["op"] in ("ground_impact", "contact_trap"):
        inner = "inner_radius" if effect["op"] == "ground_impact" else "trigger_radius"
        require(0 < quantity(effect[inner]) <= quantity(effect["radius"]), "InvalidGeometry", path,
                "inner/trigger radius must be positive and fit the effect radius")
    if effect["op"] == "contact_trap":
        require(0 < quantity(effect["damage_ratio"]) <= 1, "NumericDomain", path,
                "a trap blast is a positive part of its skill payload")
    # Issue #287 P4 (CONTENT_AND_BALANCE §4.4).
    if effect["op"] == "rot" and "ratio" in effect:
        require(0 < quantity(effect["ratio"]) < 1, "NumericDomain", path, "a rot cut is strictly between zero and one")
    if effect["op"] == "bag":
        require(quantity(effect["hp_base"]) > 0 and quantity(effect["radius"]) > 0 and quantity(effect["size"]) > 0,
                "InvalidGeometry", path, "a bag has life, a body and a blast")



def _validate_active_effect(effect, path):
    """The per-effect terms of an operation in its active form (a crafted delivery or a build card's payload)."""
    _validate_new_effect(effect, path)
    if effect["op"] in ("breach", "burn"):
        require("stacks" in effect and "basic_stacks" not in effect, "ObjectShape", path,
                "an active applies its stacks to the bodies it hits")
    if effect["op"] in ("damage", "shield"):
        quantities = [effect["base"], effect["ap_ratio"]] + ([effect["max_hp_ratio"]] if "max_hp_ratio" in effect else [])
        if "ad_ratio" in effect:
            quantities += [effect["ad_ratio"]]
        if "resist_ratio" in effect:
            quantities += [effect["resist_ratio"]]
        require(any(quantity(value) > 0 for value in quantities),
                "IneffectiveEffect", path, "effect has neither magnitude nor scaling")
        if "monster_multiplier" in effect:
            require(quantity(effect["monster_multiplier"]) > 1, "NumericDomain", path, "monster multiplier only strengthens")
    if effect["op"] == "slow":
        require(0 < quantity(effect["ratio"]) < 1, "NumericDomain", path, "slow must keep some move speed")
    if effect["op"] == "self_area":
        require(quantity(effect["radius"]) > 0, "NumericDomain", path, "area radius must be positive")



def _validate_action(target, effects, path):
    """A crafted delivery's own action: its build cards may carry its whole payload, so its own damage is optional."""
    mode = target["mode"]
    allowed = {
        "Self": frozenset(("self_area", *AREA_HIT_OPS)),
        "Unit": frozenset(("damage",)),
        "DirectionProjectile": frozenset(("damage",)),
        "GroundPoint": frozenset(("ground_impact", "damage")),
    }[mode]
    ops = _effect_set(effects, path)
    require(not ops & CARD_ONLY_OPS, "CardOnlyEffect", path,
            f"an active cannot carry card operations {sorted(ops & CARD_ONLY_OPS)}")
    require(ops <= allowed, "TargetEffectMismatch", path, "effect cannot consume this target form")
    if mode == "Self":
        require(("self_area" in ops) == bool(ops & AREA_HIT_OPS), "TargetEffectMismatch", path,
                "hit effects of a self action need exactly one self_area to name their targets")
    require(mode != "GroundPoint" or "ground_impact" in ops, "MissingHandler", path, "a ground point needs its impact")
    for effect in effects:
        _validate_active_effect(effect, path)
    if mode in ("Unit", "DirectionProjectile", "GroundPoint"):
        require(quantity(target["range"]) > 0, "NumericDomain", path, "cast range must be positive")
    if mode == "DirectionProjectile":
        require(quantity(target["projectile_radius"]) > 0, "NumericDomain", path, "projectile radius must be positive")


# Effect fields that make a card operation do something (the native importer refuses the same shapes).
_CARD_MAGNITUDES = {
    "combo_momentum": ("momentum",), "basic_cooldown_cut": ("cooldown",), "combo_knockback": ("distance",),
    "combo_double": ("damage_ratio",), "overcap_extra_hit": ("threshold", "step", "ratio"), "basic_ap_rider": ("ap_ratio",),
    "focus_attack_speed": ("ratio",), "skill_hit_momentum": ("momentum",), "auto_recast": ("damage_ratio",),
    "skill_damage_factor": ("ratio",), "hp_cost": ("ratio",), "skill_ad_rider": ("ad_ratio",), "skill_growth": ("ratio",),
    "dash_split": ("distance",), "last_stand": ("threshold",), "reaction_momentum": ("momentum",), "armor_to_hp": ("max_hp",),
    "missing_hp_attack_speed": ("ratio",), "haste_momentum": ("haste", "momentum"),
    "idle_charge": ("ratio",), "element_aura": ("radius",), "reaction_factor": ("ratio", "radius"),
    "dash_ice": ("width", "duration"), "ground_growth": ("ratio", "interval"),
    "idle_ready_amp": ("ratio",), "thorns": ("ratio",), "skill_lifesteal": ("ratio",), "lifesteal": ("max_hp_ratio",),
    "basic_projectile": ("distance", "speed", "radius"), "combo_sweep": ("angle", "ratio"),
    "speed_factor": ("ratio",), "control_amp": ("ratio",), "shield_spend": ("ratio",), "shield_damage": ("ratio",), "recent_cast_amp": ("ratio",),
    "dash_ram": ("ratio", "distance"), "tally": ("base",),
    "shield_burst_break": ("radius",),
    "brain_speed": ("ap_step", "attack_speed_ratio", "base"),
    "spellblade_echo": ("ap_ratio", "radius"),
    "heavy_mallet": ("threshold", "convert_ratio", "max_ratio", "wall_stun"),
    "projectile_flight_amp": ("distance", "ratio", "max_ratio"),
    "eagle_stance": ("distance",),
    "runaway_train": ("speed_ratio", "distance_ratio", "wall_refund"),
    "skate_blade": ("distance",),
    "tonnage_crush": ("max_hp_ratio", "monster_ratio"),
    "hulking_presence": ("hp_step", "area_ratio", "knockback_cut"),
    "iron_hedgehog": ("resist_ratio",),
    "fuel_the_fire": ("settle_duration",),
    "rogue_works": ("hp_share",),
    "martial_scholar": ("ad_threshold", "momentum_steal", "skill_bonus"),
    "bag_burst": ("ratio",), "crit_heal": ("ratio",), "armor_to_ad": ("ratio",),
    "shield_store": ("ratio", "expiry_ratio", "cap", "radius", "fallback_shield", "fallback_duration"),
    "creation_burst": ("ratio", "radius"),
    "share_yield": ("ratio",), "link_line": ("ratio", "hp", "radius", "duration"), "tab": ("duration",),
    "blink_back": ("window",),
    "chase_steal": ("ratio", "resist_ratio"), "element_handoff": ("window",), "juggle": ("ratio",),
    "bulk_shove": ("distance",), "hp_paid_damage": ("ratio",),
    "rapid_fire": ("ratio",), "sweet_spot": ("flight_ratio", "inner_ratio", "outer_ratio"), "head_on": ("ratio",),
    "hp_lead": ("distance",), "guard_rebound": ("distance", "refund"), "crowd_surge": ("ratio", "max_ratio"),
    "quick_wit": ("ratio", "max_ratio"),
}
def _validate_build_card(row, ops, zone_interval):
    """Modular skill crafting: a build card is a self-contained bundle in the plain forms LDSkillCraft merges (the native
    importer's BuildShape refuses the same shapes). Returns the one interval every build card's zone pulses at."""
    identity = row["id"]
    require(not ops & BUILD_RIDER_OPS or "damage" in ops, "MissingHandler", identity,
            "a build card's momentum, dash-back, lifesteal or swap rides a damaging hit it carries")
    require("pull" not in ops or "knockback" in ops, "MissingHandler", identity, "a build card's pull turns a knockback it carries")
    # Rule 1: a flight shaper also shapes the bodies its host knocks, so it requires a host that flies (wall_bounce also turns
    # the host's bags and walls, so it fits any host).
    require(not ops & {"projectile_return", "projectile_flight_amp", "projectile_pierce"} or "flies" in row.get("requires", ()),
            "MissingHandler", identity, "a build card shaping flights and knocked bodies requires a host that flies")
    require(("zone" in ops) == bool(ops & ZONE_PAYLOAD_OPS), "MissingHandler", identity,
            "a build card's zone carries a payload and a zone payload its zone")
    zone = next((effect for effect in row["effects"] if effect["op"] == "zone"), None)
    for effect in row["effects"]:
        op = effect["op"]
        plain = True
        if op == "zone":
            plain = effect["delay"]["ms"] == 0 and effect["count"] * effect["interval"]["ms"] == effect["duration"]["ms"]
            require(zone_interval is None or effect["interval"]["ms"] == zone_interval, "InvalidTiming", identity,
                    "build card zones pulse at one interval")
            zone_interval = effect["interval"]["ms"]
        elif op == "zone_burn":
            plain = zone is not None and effect["interval"]["ms"] == zone["interval"]["ms"]
        elif op == "pull":
            plain = "base" not in effect and "ad_ratio" not in effect
        elif op == "momentum_gain":
            plain = not effect.get("center", False)
        elif op == "momentum_steal":
            plain = "delay" not in effect and "free_cast" not in effect
        elif op == "bag":
            plain = "hp_ratio" not in effect
        elif op == "dash":
            plain = "ghost" not in effect
        elif op == "stat_scale":
            # A scaled term the host may lack is carried by the same card, or a displacement the card requires of its host.
            displaces = "knockback" in ops or "displace" in row.get("requires", ())
            flies = "flies" in row.get("requires", ())
            plain = {"shield": "shield" in ops, "impact_damage": displaces, "knockback": displaces,
                     "momentum": "damage" in ops, "control": bool(ops & {"stun", "slow", "knockback"}),
                     "flight_speed": flies, "knockback_distance": flies}.get(effect["term"], True)
        elif op == "contact_trap":
            plain = "wire_distance" not in effect and "wire_base" not in effect and "wire_ap_ratio" not in effect
        require(plain, "ObjectShape", identity, "a build card's effect takes the plain form the composer merges")
    return zone_interval


# The generic passive's optional terms (one at least).
AMP_TERMS = {"delivery_amp": ("area_ratio", "range_ratio", "speed_ratio", "duration_ratio")}


# Spec §7 P5: skill cards that only fit some hosts name them (K07, K10 by delivery; K05, K11 a host that controls).
CONTROL_OPS = frozenset(("stun",))


def _validate_cards(data):
    """Spec §6: one card row per definition in ascending native order; each carries only the operations of its form."""
    previous = 0
    names = set()
    build_zone_interval = None
    for row in data["cards"]:
        identity = row["id"]
        require(row["native_id"] > previous, "CardOrder", "cards", "cards are authored once each in ascending native ID order")
        previous = row["native_id"]
        require(len(set(row["vocab"])) == len(row["vocab"]), "InvalidReference", identity, "vocabulary keys are distinct")
        require(row["stat"] in STAT_CONTRACTS, "InvalidReference", identity, "a card adds its point to one of the five stats")
        ops = _effect_set(row["effects"], identity)
        require(ops <= FORM_OPS[row["form"]], "CardForm", identity,
                f"a {row['form']} card cannot carry {sorted(ops - FORM_OPS[row['form']])}")
        require(row["form"] == "build" or ("requires" not in row and "exclusive" not in row), "CardForm", identity,
                "only a build card requires host terms or excludes other cards")
        if "requires" in row:
            require(len(set(row["requires"])) == len(row["requires"]), "InvalidReference", identity, "a required term is named once")
        require(row["form"] == "skill" or ("host_hit_types" not in row and "host_control" not in row), "CardForm", identity,
                "only a skill card limits its host")
        if "host_hit_types" in row:
            require(len(set(row["host_hit_types"])) == len(row["host_hit_types"]), "InvalidReference", identity,
                    "host hit types are distinct")
        require(("reshape" in ops) <= (row["form"] == "build" or "host_hit_types" in row or "host_control" in row), "CardHost",
                identity, "a reshaping card names the hosts it fits")
        build = row["form"] == "build"
        require(not build or bool(ops - {"craft_cost"}), "IneffectiveEffect", identity,
                "a build card carries a payload or a modifier beside its costs")
        if build:
            build_zone_interval = _validate_build_card(row, ops, build_zone_interval)
        require(("control_amp" in ops) <= (build or row["form"] == "body" or "host_control" in row), "CardHost", identity,
                "a control card fits a host that controls")
        require(("choose_element" in row) == bool(ops & CHOSEN_ELEMENT_OPS), "CardElementChoice", identity,
                "an element aura or an element ground names its element choices and nothing else does")
        if "choose_element" in row:
            require(len(set(row["choose_element"])) == len(row["choose_element"]), "InvalidReference", identity,
                    "element choices are distinct")
            require(set(row["choose_element"]) <= set(AURA_ELEMENTS), "InvalidReference", identity,
                    "an aura holds an element a target can hold")
        if row.get("camp"):
            require(row["form"] == "body" and ops <= CAMP_CARD_OPS, "CardForm", identity,
                    "a camp card is a body card whose operations run on a camp member")
        for effect in row["effects"]:
            if effect["op"] == "overheal_shield":
                # Healing overflow or actual direct damage: exactly one positive share.
                shares = [key for key in ("cap_ratio", "damage_ratio") if key in effect]
                require(len(shares) == 1 and quantity(effect[shares[0]]) > 0, "IneffectiveEffect", identity,
                        "an overheal shield names one positive cap_ratio or damage_ratio")
                # Y29's own live shield is capped at shield_cap of max HP; only a burn shield names it.
                require(("shield_cap" in effect) == ("damage_ratio" in effect)
                        and ("shield_cap" not in effect or quantity(effect["shield_cap"]) > 0), "IneffectiveEffect", identity,
                        "a burn shield (and only it) names a positive shield_cap")
            fields = _CARD_MAGNITUDES.get(effect["op"])
            if fields is not None:
                require(all(quantity(effect[key]) > 0 for key in fields), "IneffectiveEffect", identity,
                        f"{effect['op']} needs positive {', '.join(fields)}")
            if build and effect["op"] in BUILD_PAYLOAD_OPS:
                # A build card's payload joins its delivery's hits, so it takes the operation's active form.
                _validate_active_effect(effect, identity)
            elif effect["op"] in ("breach", "burn"):
                require("basic_stacks" in effect and "stacks" not in effect, "ObjectShape", identity,
                        "a card applies its stacks with each primary basic hit")
            if effect["op"] == "craft_cost":
                terms = [key for key in ("momentum", "cooldown", "windup", "hp", "slow", "vulnerable") if key in effect]
                require(terms and all(quantity(effect[key]) > 0 for key in terms), "IneffectiveEffect", identity,
                        "a craft cost names at least one positive momentum, cooldown, windup, health, self slow or self vulnerability")
                require(("slow" in effect) == ("slow_duration" in effect), "ObjectShape", identity,
                        "a craft cost's self slow names its ratio and duration")
                require("slow" not in effect or quantity(effect["slow"]) < 1, "NumericDomain", identity,
                        "a self slow leaves some move speed")
            if effect["op"] == "hp_damage":
                require(any(key in effect and quantity(effect[key]) > 0 for key in ("max_hp_ratio", "ratio"))
                        and quantity(effect["limit"]) > 0, "IneffectiveEffect", identity,
                        "a health share names a positive share and a positive cap against monsters")
            if effect["op"] == "stat_scale":
                require(quantity(effect["ratio"]) > 0, "IneffectiveEffect", identity, "a stat scaling names a positive ratio")
                if "duration" in effect or "distance" in effect:
                    require(effect["stat"] == "MoveSpeed" and effect["term"] == "knockback_distance"
                            and "duration" in effect and "distance" in effect and quantity(effect["distance"]) > 0,
                            "ObjectShape", identity, "a run-up needs both a walk window and a full-charge distance")
            if effect["op"] == "juggle":
                require(("window" in effect) == ("landing_ratio" in effect),
                        "ObjectShape", identity, "a landing bonus needs both a ratio and a window")
            if effect["op"] == "flight":
                factors = [quantity(effect[key]) for key in ("speed_ratio", "radius_ratio", "range_ratio") if key in effect]
                require(factors and all(0.1 <= factor <= 10 and factor != 1 for factor in factors), "NumericDomain", identity,
                        "a flight shape changes a term by a factor between 0.1 and 10")
            if effect["op"] == "charge":
                require(0 < quantity(effect["ratio"]) <= 1 and 0 < quantity(effect["slow"]) < 1, "NumericDomain", identity,
                        "a charge grows its release by a positive part at most once more and leaves some move speed")
            if effect["op"] == "all_in":
                require(1 < quantity(effect["max_ratio"]) <= 10, "NumericDomain", identity, "an all-in grows its release up to a cap")
            if effect["op"] == "tether":
                require(0 < quantity(effect["length"]) < quantity(effect["break"]), "NumericDomain", identity,
                        "a tether breaks beyond its length")
            if effect["op"] in ("push_transfer", "push_rebound", "low_hp_amp"):
                require(0 < quantity(effect["ratio"]) <= 1, "NumericDomain", identity, "a push share is a positive part")
            if effect["op"] == "tape":
                require(0 < quantity(effect["slow"]) < 1 and quantity(effect["length"]) > 0, "NumericDomain", identity,
                        "a tape has a length and slows by part")
            if effect["op"] == "control_guard":
                require(0 < quantity(effect["ratio"]) < 1, "NumericDomain", identity, "a control guard keeps part of the control")
            if effect["op"] == "hit_refund":
                require(0 < quantity(effect["ratio"]) < 1, "NumericDomain", identity, "a hit refund returns part of the cooldown")
            if effect["op"] == "empower_basic":
                require(effect.get("trigger") == "DashComplete" and "charges" in effect, "ObjectShape", identity,
                        "a card's empowered basic is armed by a completed dash and names its charges")
                require(any(quantity(effect[key]) > 0 for key in ("base", "ad_ratio", "ap_ratio")), "IneffectiveEffect",
                        identity, "an empowered attack adds neither damage nor scaling")
            if effect["op"] in ("kill_growth", "control_growth"):
                _positive_stats(effect["stats"], identity)
                require(set(effect["stats"]) <= {"ADFlat", "APFlat", "ResistFlat"}, "UnknownField",
                        identity, "match growth adds flat attack, power or resistance")
            if effect["op"] == "speed_factor":
                below = effect["trigger"] == "AttackSpeedBelow"
                require(("threshold" in effect and "step" in effect and "step_ratio" not in effect) if below
                        else ("step_ratio" in effect and "threshold" not in effect and "step" not in effect), "ObjectShape",
                        identity, "an attack-speed factor names its threshold and step; a move-speed factor its step ratio")
                require(row["form"] == "body", "CardForm", identity, "a speed factor is a body card")
            if effect["op"] == "skill_crit" and "stats" in effect:
                _positive_stats(effect["stats"], identity)
                require(set(effect["stats"]) == {"CritChanceBonusRatio"}, "UnknownField", identity,
                        "skill_crit only grants CritChanceBonusRatio")
            if effect["op"] == "hit_growth":
                _positive_stats(effect["stats"], identity)
                require(row["form"] == "body", "CardForm", identity, "basic hits grow a body card")
                require(set(effect["stats"]) <= {"ADFlat", "APFlat", "AttackSpeedBonusRatio"}, "UnknownField",
                        identity, "basic hits grow attack, power or attack speed")
            if effect["op"] == "reshape":
                fields = {key for key in ("area", "range", "far", "far_ratio", "control") if key in effect}
                require(fields and all(quantity(effect[key]) > 0 for key in fields), "IneffectiveEffect", identity,
                        "a reshape changes at least one term")
                require(("far" in fields) == ("far_ratio" in fields), "ObjectShape", identity, "a far bonus names its distance")
                require("area" not in fields or quantity(effect["area"]) > 1, "NumericDomain", identity, "an area only grows")
            if effect["op"] in AMP_TERMS:
                terms = [key for key in AMP_TERMS[effect["op"]] if key in effect]
                require(terms and all(quantity(effect[key]) > 0 for key in terms), "IneffectiveEffect", identity,
                        f"{effect['op']} changes at least one term")
            if effect["op"] == "delivery_amp":
                reaches = set(CRAFT_MODES) if effect["delivery"] == "any" else {effect["delivery"]}
                require("range_ratio" not in effect or reaches - {"Self"}, "IneffectiveEffect", identity,
                        "a self delivery has no cast range")
                require("speed_ratio" not in effect or "DirectionProjectile" in reaches, "IneffectiveEffect", identity,
                        "only a directional delivery flies")


# The crafted deliveries a build card fits (LDSkillCraft::Fits): every payload it carries must reach the delivery, and one of
# its effects must act on what such a skill could carry (rule A: a modifier term the delivery has no use for stays inert,
# EffectActs; one that needs what the skill does not carry yet waits for it, Missing). Payload limits: the Deliveries of the
# op's registry row (a chain, a swap or a tether needs a unit or a flight, a leap a ground point or a unit, ...); every other
# payload rides any delivery. A reshape acts where one of its terms does
# (LDSkillCraft::ReshapeActs): the area anywhere (a locked skill's creations under its target), the cast range anywhere (a self
# skill's own dash or recoil), the far bonus on every delivery but a self area, the control time anywhere; a delivery_amp on the
# deliveries it names where a term acts (area and range anywhere, speed on a flight or a self skill's own move, duration
# anywhere); a stat_scale area anywhere; a craft_cost acts nowhere.
CRAFT_MODES = ("GroundPoint", "DirectionProjectile", "Unit", "Self")
_NOT_SELF = frozenset(CRAFT_MODES) - {"Self"}
# The payloads only some deliveries deliver (their registry rows' Deliveries).
_PAYLOAD_MODES = MappingProxyType({name: row["Deliveries"] for name, row in EFFECT_OP_ROWS.items() if "Deliveries" in row})


def build_card_deliveries(card):
    modes = set(CRAFT_MODES)
    acts = set()
    for effect in card["effects"]:
        op = effect["op"]
        modes &= _PAYLOAD_MODES.get(op, set(CRAFT_MODES))
        if op == "craft_cost":
            continue
        if op == "reshape":
            if "area" in effect or "range" in effect or "control" in effect:
                acts |= set(CRAFT_MODES)
            if "far" in effect:
                acts |= _NOT_SELF
        elif op == "delivery_amp":
            named = set(CRAFT_MODES) if effect["delivery"] == "any" else {effect["delivery"]}
            terms = set()
            if "area_ratio" in effect or "range_ratio" in effect or "duration_ratio" in effect:
                terms |= set(CRAFT_MODES)
            if "speed_ratio" in effect:
                terms |= {"DirectionProjectile", "Self"}
            acts |= named & terms
        else:
            acts |= set(CRAFT_MODES)
    return modes & acts


def _validate_recipes(data):
    """Recipes name signature build-card combinations (LDSkillCraft::MatchRecipe): each row names its delivery (or any)
    and the build cards a skill must hold, each at least its copies (a card with element choices may name the chosen element
    its copies must hold). Row order breaks specificity ties."""
    cards = {row["id"]: row for row in data["cards"]}
    zone_interval = next((effect["interval"]["ms"] for row in data["cards"] if row["form"] == "build"
                          for effect in row["effects"] if effect["op"] == "zone"), None)
    seen = set()
    signatures = set()
    for row in data["recipes"]:
        identity = row["id"]
        require(identity.startswith("recipe_") and identity not in seen, "DuplicateId", identity,
                "a recipe id starts with recipe_ and appears once")
        seen.add(identity)
        names = [entry["card"] for entry in row["cards"]]
        keys = [(entry["card"], entry.get("element")) for entry in row["cards"]]
        require(len(set(keys)) == len(keys), "InvalidReference", identity, "a recipe names each card (and element) once")
        for entry in row["cards"]:
            if "element" in entry:
                require(entry["element"] in cards.get(entry["card"], {}).get("choose_element", ()), "InvalidReference",
                        identity, f"{entry['card']} does not offer the element {entry['element']}")
        require(sum(entry["copies"] for entry in row["cards"]) >= 2, "NumericDomain", identity,
                "a recipe names a combination of at least two copies")
        # Phase 4 P4-A: a body recipe (delivery "body") names body cards the body holds (LDSkillCraft::BodyRecipe).
        body = row["delivery"] == "body"
        modes = set(CRAFT_MODES) if row["delivery"] == "any" else set() if body else {row["delivery"]}
        for name in names:
            if body:
                require(name in cards and cards[name]["form"] == "body", "InvalidReference", identity,
                        f"{name} is not a body card")
                continue
            require(name in cards and cards[name]["form"] == "build", "InvalidReference", identity,
                    f"{name} is not a build card")
            modes &= build_card_deliveries(cards[name])
        require(body or bool(modes), "InvalidReference", identity, "no delivery fits every card of the recipe")
        signature = (row["delivery"], frozenset((entry["card"], entry.get("element"), entry["copies"]) for entry in row["cards"]))
        require(signature not in signatures, "DuplicateId", identity, "an earlier recipe has the same delivery and cards")
        signatures.add(signature)
        _validate_recipe_effects(row, cards, zone_interval)


def _validate_recipe_effects(row, cards, zone_interval):
    """What a completed recipe adds to its skill (LDSkillCraft::RecipeRows): build-card rows in the plain forms the composer
    merges, free of cost. Its zone rows join the ground layer of one of its cards (layer_card): a zone payload joins that
    card's zone, a zone of its own stands on a card without one. A ground_mark leaves the recipe's ground_element. The native
    importer (Recipes) refuses the same rows."""
    identity = row["id"]
    effects = row["effects"]
    ops = _effect_set(effects, identity)
    if row["delivery"] == "body":
        require(ops <= FORM_OPS["body"] - {"craft_cost", "hp_cost"}, "CardForm", identity,
                "a body recipe adds body-card operations and costs nothing")
        require("layer_card" not in row and "ground_element" not in row, "InvalidReference", identity,
                "a body recipe joins no ground layer and leaves no ground")
        return
    require(ops <= FORM_OPS["build"] - {"craft_cost"}, "CardForm", identity, "a recipe adds build-card operations and costs nothing")
    require(not ops & (BUILD_RIDER_OPS | {"pull"}), "MissingHandler", identity,
            "a recipe adds no rider that needs a hit or a push of its own")
    require(("ground_mark" in ops) == ("ground_element" in row), "CardElementChoice", identity,
            "a recipe ground names its element and nothing else does")
    layer = row.get("layer_card")
    require(bool(ops & ({"zone"} | ZONE_PAYLOAD_OPS)) == (layer is not None), "InvalidReference", identity,
            "a recipe's zone rows name the card whose ground they join, and only they do")
    zone = next((effect for effect in effects if effect["op"] == "zone"), None)
    if layer is not None:
        require(layer in {entry["card"] for entry in row["cards"]}, "InvalidReference", identity,
                "a recipe's layer card is one of its cards")
        layer_zone = next((effect for effect in cards[layer]["effects"] if effect["op"] == "zone"), None)
        require((zone is None) == (layer_zone is not None), "MissingHandler", identity,
                "a recipe's zone payload joins its layer card's zone; a zone of its own stands on a layer without one")
        zone = zone or layer_zone
        require(zone is not None and bool(ops & ZONE_PAYLOAD_OPS), "MissingHandler", identity,
                "a recipe's zone carries a payload")
    for effect in effects:
        op = effect["op"]
        if op == "zone":
            require(effect["delay"]["ms"] == 0 and effect["count"] * effect["interval"]["ms"] == effect["duration"]["ms"],
                    "ObjectShape", identity, "a build card's effect takes the plain form the composer merges")
            require(zone_interval is None or effect["interval"]["ms"] == zone_interval, "InvalidTiming", identity,
                    "build card zones pulse at one interval")
        elif op == "zone_burn":
            require(effect["interval"]["ms"] == zone["interval"]["ms"], "ObjectShape", identity,
                    "a build card's effect takes the plain form the composer merges")
        fields = _CARD_MAGNITUDES.get(op)
        if fields is not None:
            require(all(quantity(effect[key]) > 0 for key in fields), "IneffectiveEffect", identity,
                    f"{op} needs positive {', '.join(fields)}")
        if op in BUILD_PAYLOAD_OPS:
            _validate_active_effect(effect, identity)
        if op == "tether":
            require(0 < quantity(effect["length"]) < quantity(effect["break"]), "NumericDomain", identity,
                    "a tether breaks beyond its length")
        if op in ("push_transfer", "push_rebound", "low_hp_amp"):
            require(0 < quantity(effect["ratio"]) <= 1, "NumericDomain", identity, "a push share is a positive part")


def ability_vocab(ability):
    """Spec §6.3: a skill's vocabulary follows from its element, delivery, control, displacement and shield."""
    ops = {effect["op"] for effect in ability["effects"]}
    vocab = set()
    if ability["element"] != "none" or ops & ELEMENT_OPS:
        vocab.add("element")
    if ops & {"ground_impact"}:
        vocab.add("ground")
    if ops & CONTROL_OPS:
        vocab.add("control")
    if ops & {"knockback"}:
        vocab.add("knockback")
    if ability["hit_type"] in ("projectile", "area"):
        vocab.add("area")
    if ability["hit_type"] in ("targeted", "projectile"):
        vocab.add("range")
    return [key for key in CARD_VOCAB if key in vocab]


# Modular skill crafting: the delivery blanks the installed build cards compose into, one row per Q/W/E slot and delivery
# (craft_<slot>_<delivery>); a row is learnable only into its own slot, and a slot's rows share one cooldown family.
CRAFT_DELIVERIES = {"ground": ("GroundPoint", {"ground_impact", "damage"}), "directional": ("DirectionProjectile", {"damage"}),
                    "targeted": ("Unit", {"damage"}), "self": ("Self", {"self_area", "damage"})}
CRAFT_SLOTS = ("q", "w", "e")
ACTIVE_CONTRACTS = {f"craft_{slot}_{delivery}": contract for slot in CRAFT_SLOTS
                    for delivery, contract in CRAFT_DELIVERIES.items()}
# #198: the five point-bought stats and the bonuses one point of each adds (flat and additive percent terms).
STAT_CONTRACTS = {
    "stat_physique": {"MaxHPFlat", "HPRegenFlat"},
    "stat_thick_skin": {"ResistFlat"},
    "stat_strength": {"ADFlat", "CritChanceBonusRatio"},
    "stat_brains": {"APFlat", "CooldownHasteFlat", "MomentumRegenFlat"},
    "stat_agility": {"AttackSpeedBonusRatio", "MoveSpeedBonusRatio"},
}

def validate_definitions(data, ids):
    collections = {"character": [data["character"]], "abilities": data["abilities"], "stats": data["stats"],
                   "cards": data["cards"],
                   "monsters": data["camps"]["monsters"] + [data["boss"]]}
    all_ids = set()
    for section, rows in collections.items():
        index = rows_by_id(rows, section)
        require(set(index) <= set(ids[section]), "UnknownId", section, "unknown or retired content ID")
        require(not all_ids.intersection(index), "DuplicateId", section, "definition appears in another category")
        all_ids.update(index)
        for row in rows:
            row["native_id"] = ids[section][row["id"]]

    for ability in data["abilities"]:
        identity = ability["id"]
        require(identity in ACTIVE_CONTRACTS, "MissingHandler", identity, "no active definition projection")
        mode, effects = ACTIVE_CONTRACTS[identity]
        require(ability["target"]["mode"] == mode, "TargetEffectMismatch", identity, "wrong definition target")
        _validate_action(ability["target"], ability["effects"], identity)
        require(_effect_set(ability["effects"], identity) == effects, "MissingHandler", identity,
                "definition has missing or extra effects")
        # A slot's rows share its family (cd_craft_q|w|e), so changing the slot's delivery keeps its cooldown.
        require(ability["cooldown_family"] == "cd_" + "_".join(identity.split("_")[:2]), "InvalidReference", identity,
                "wrong cooldown family")
    stats = rows_by_id(data["stats"], "stats")
    require(set(stats) == set(STAT_CONTRACTS), "StatSet", "stats", "exactly the five point-bought stats are required")
    for identity, stat in stats.items():
        require(set(stat["per_point"]) == STAT_CONTRACTS[identity], "UnknownField", identity,
                "stat definition does not declare these per-point bonuses")
        _positive_stats(stat["per_point"], identity)
    _validate_cards(data)
    _validate_recipes(data)
    for ability in data["abilities"]:
        ability["vocab"] = ability_vocab(ability)

    for row in (*data["abilities"], *data["cards"], *data["recipes"]):
        for effect in all_effects(row):
            effect["opcode"] = ids["effect_ops"][effect["op"]]
            _validate_effect_fields(effect, row["id"])

    display = rows_by_id(data["display"], "display")
    recipe_ids = {row["id"] for row in data["recipes"]}
    require(not recipe_ids & all_ids, "DuplicateId", "recipes", "a recipe id appears in another category")
    expected_display = all_ids | recipe_ids | set(ids["statuses"])
    require(set(display) == expected_display, "DisplayReference", "display", "missing or extra display definition")
    abilities = rows_by_id(data["abilities"], "abilities")
    cards = rows_by_id(data["cards"], "cards")
    names = set()
    for identity, row in display.items():
        icon = "icon_" + identity
        require(row["name_key"] == identity + ".name" and row["description_key"] == identity + ".description"
                and row["icon_id"] == icon, "DisplayReference", identity, "non-canonical display reference")
        if identity == data["character"]["id"]:
            require(row.get("portrait_icon_id") == "portrait_" + identity,
                    "DisplayReference", identity, "missing character portrait")
        else:
            require("portrait_icon_id" not in row, "DisplayReference", identity, "portrait belongs only to character")
        for field in ("name_text", "description_text"):
            display_text(row[field], f"{identity}.{field}", field == "name_text")
        # P3-D: a card's face sentence keeps to two lines; its foot line and the hover's supplementary line carry what the
        # face leaves out. Both are plain prose (no digits, no placeholders) and only cards have them.
        for field in CARD_SUPPLEMENT_FIELDS:
            if field in row:
                require(identity in cards, "DisplayReference", identity, f"{field} belongs only to cards")
                display_text(row[field], f"{identity}.{field}", False)
                require("[" not in row[field] and "]" not in row[field], "CardTemplate", f"{identity}.{field}",
                        "supplementary card text has no placeholders")
        if identity in abilities:
            card_template(row["description_text"], abilities[identity]["effects"], f"{identity}.description_text")
        elif identity in cards:
            card_template(row["description_text"], cards[identity]["effects"], f"{identity}.description_text")
        elif identity in stats:
            stat_template(row["description_text"], stats[identity]["per_point"], f"{identity}.description_text")
        require(row["name_text"] not in names, "DisplayText", identity, "duplicate display name")
        names.add(row["name_text"])
    return collections


CARD_FIELDS = frozenset(("amount", "duration", "ratio", "count", "radius", "distance", "interval", "delay",
                         "secondary_ratio", "secondary_duration", "basic_count", "refund", "burst", "limit",
                         "multiplier", "angle", "cost_ratio", "extra_duration", "step", "threshold", "growth"))
CARD_PLACEHOLDER = re.compile(r"\[([a-z_]+)\.([A-Za-z_]+)\]")
# A stat card names one bonus of its single point: [per_point.<Stat>].
PER_POINT = "per_point"


def _template_brackets(text, path):
    require("[" not in CARD_PLACEHOLDER.sub("", text) and "]" not in CARD_PLACEHOLDER.sub("", text),
            "CardTemplate", path, "a bracket outside a [op.field] placeholder")


def card_template(text, effects, path):
    """#147/#198: [op.field] placeholders of an active's card text read one effect of its single value set."""
    _template_brackets(text, path)
    for op, field in CARD_PLACEHOLDER.findall(text):
        require(op in EFFECT_OPS and (field in CARD_FIELDS or field in STAT_FIELDS), "CardTemplate", path,
                f"unknown placeholder [{op}.{field}]")
        effect = next((effect for effect in effects if effect["op"] == op), None)
        require(effect is not None and (field in CARD_FIELDS or field in effect.get("stats", {})), "CardTemplate", path,
                f"[{op}.{field}] names no effect of this active")


def stat_template(text, per_point, path):
    """#198: [per_point.<Stat>] placeholders of a stat's card text read one bonus of a single point."""
    _template_brackets(text, path)
    for op, field in CARD_PLACEHOLDER.findall(text):
        require(op == PER_POINT and field in per_point, "CardTemplate", path,
                f"[{op}.{field}] names no per-point bonus of this stat")


def display_text(text, path, allow_digits):
    require(type(text) is str and text != "", "DisplayText", path, "display text is required")
    require(DISPLAY_TEXT_FORBIDDEN.search(text) is None, "DisplayText", path,
            "display text contains a forbidden character")
    require(text[0] not in DISPLAY_TEXT_EDGE and text[-1] not in DISPLAY_TEXT_EDGE, "DisplayText", path,
            "display text has leading or trailing space")
    require(allow_digits or DISPLAY_DESCRIPTION_DIGIT.search(text) is None, "DisplayText", path,
            "display description contains digits; numbers come from typed fields")


def all_effects(row):
    yield from row.get("effects", [])


def validate_numbers(data):
    params = data["parameters"]
    p = lambda key: quantity(params[key])
    level_steps = data["progression"]["max_level"] - 1
    for stat in ("MaxHP", "AD", "Resist", "HPRegen"):
        key = "STAT." + stat
        minimum, maximum = p(key + ".Min"), p(key + ".Max")
        base, growth = p(key + ".Base"), p(key + ".PerLevel")
        require(minimum <= base <= base + level_steps * growth <= maximum,
                "StatBounds", key, "base/level growth is outside the declared projection bounds")
        if stat != "HPRegen":
            checked_add(params[key + ".Base"]["p2"], checked_mul(level_steps, params[key + ".PerLevel"]["p2"], key), key)
    require(p("STAT.AP.Min") <= p("STAT.AP.Base") <= p("STAT.AP.Max"),
            "StatBounds", "STAT.AP", "base AP is outside the declared projection bounds")
    require(p("STAT.MaxHP.Min") > 0 and p("STAT.MaxHP.Base") > 0,
            "NumericDomain", "STAT.MaxHP", "alive characters require positive HP")
    require(p("STAT.AD.Base") > 0, "NumericDomain", "STAT.AD.Base", "initial basic attack requires positive damage")
    require(p("STAT.CooldownHaste.Base") <= p("STAT.CooldownHaste.Max"), "StatBounds", "Haste", "inverted bounds")
    for base, prefix in (("STAT.BaseAttackSpeed", "STAT.AttackSpeed"),
                         ("UNIT.MoveSpeedCmPerSec", "STAT.MoveSpeed"),
                         ("UNIT.BasicAttackRangeCm", "STAT.AttackRange")):
        require(0 < p(prefix + ".Min") <= p(base) <= p(prefix + ".Max"),
                "StatBounds", prefix, "base must be within positive bounds")
    require(p("UNIT.CollisionRadiusCm") > 0 and p("UNIT.BasicAttackRangeCm") >= 2 * p("UNIT.CollisionRadiusCm"),
            "InvalidGeometry", "UNIT", "basic attack cannot require overlapping bodies")
    require(0 <= p("VISION.NeutralHeightCm") < p("VISION.FullHeightCm"),
            "InvalidGeometry", "VISION", "neutral height must be below the full height transition")
    require(0 < p("VISION.UphillRadiusScale") <= 1 <= p("VISION.DownhillRadiusScale"),
            "InvalidGeometry", "VISION", "uphill and downhill scales must bracket the base radius")
    for key in ("VISION.RadiusCm", "CAPTURE.RadiusCm", "CAMP.ResetArrivalRadiusCm",
                "AIRDROP.PickupRadiusCm", "CAMP.ClearOrbRadiusCm",
                "TURF.DeliveryRadiusCm", "TURF.PickupRadiusCm",
                "OBJECTIVE.FlagRadiusCm", "OBJECTIVE.ArenaRadiusCm", "EXPLORE.LockerRadiusCm", "EXPLORE.PeddlerOffsetCm",
                "DAILY.TyphoonPushCm", "DAILY.BumperPushCm", "DAILY.ContagionRadiusCm", "DAILY.TetherReachCm", "DAILY.TetherLengthCm", "FIELD.SpawnSeparationCm", "FIELD.SpawnCaptureDistanceCm",
                "FIELD.SpawnPatrolMarginCm", "FIELD.MapRecoverySeparationCm", "FIELD.MapRecoverySightCm",
                "AIRDROP.FieldClearanceCm", "AIRDROP.FieldSeparationCm",
                "PRESENTATION.ThreatWideAreaRadiusCm", "PRESENTATION.ThreatDisplaceCm", "PRESENTATION.ThreatFarCm",
                "PRESENTATION.ThreatFrameLiftCm", "COMBAT.PinMinRemainingCm", "COMBAT.CommitDisplaceCm",
                "OBJECTIVE.EscortDockPushMinCm", "OBJECTIVE.EscortDockPushMaxCm", "OBJECTIVE.EscortDockPushStepCm",
                "OBJECTIVE.EscortDockCoreClearCm", "CHASE.RouteThroatCm", "CHASE.BoostTwinDetourCm", "AI.RouteSwitchBacktrackCm"):
        require(p(key) > 0, "InvalidGeometry", key, "distance must be positive")
    require(0 < params["PRESENTATION.ThreatAreaDamageRatio"]["bp"] <= params["PRESENTATION.ThreatHeavyDamageRatio"]["bp"],
            "NumericDomain", "PRESENTATION.ThreatAreaDamageRatio", "the wide-area damage bar must be positive and not above the heavy one")
    for key in ("FIELD.SpawnPoolMin", "FIELD.MapRecoveryCount"):
        require(1 <= params[key] <= 48, "NumericDomain", key, "count must fit the 48 sampled candidates and view orbs")
    rune_weights = ("Speed", "Arcane", "Stealth", "Shield", "Damage")
    require(all(p("RUNE." + name + "Weight") > 0 for name in rune_weights)
            and sum(p("RUNE." + name + "Weight") for name in rune_weights) == 1,
            "NumericDomain", "RUNE", "rune weights must be positive and sum to one")
    require(0 < p("RUNE.LowDrop") < p("RUNE.MidDrop") < p("RUNE.HighDrop") < p("RUNE.UpperDrop") < p("RUNE.EliteDrop")
            < p("RUNE.AncientDrop") <= 1
            and 0 < p("RUNE.ArcaneCut") < 1
            and all(p("RUNE." + name) > 0 for name in ("SpeedBonus", "ShieldMaxHP", "DamageBaseAD", "DamageSpellAmp"))
            and 1 <= params["RUNE.MapCount"] <= 48 - params["FIELD.MapRecoveryCount"],
            "NumericDomain", "RUNE", "invalid rune modifiers, drop chances or map count")
    for name in ("ResistanceScale", "HasteScale"):
        require(quantity(data["formulas"][name]) > 0, "NumericDomain", name, "formula denominator scale must be positive")
    require(p("STAT.CritMultiplier") >= 1, "NumericDomain", "STAT.CritMultiplier", "critical multiplier must not reduce damage")
    require(quantity(data["character"]["basic_attack"]["ad_ratio"]) == 1,
            "NumericDomain", "basic_attack", "initial basic damage is exactly AD")
    dash = data["character"]["dash"]
    require(quantity(dash["distance"]) > 0, "InvalidGeometry", "character.dash", "dash distance must be positive")
    require(dash["duration"]["ms"] < dash["cooldown"]["ms"], "InvalidTiming", "character.dash",
            "dash must end before its cooldown does")
    interval = ceil_fraction(1000 / p("STAT.BaseAttackSpeed"), "basic attack interval")
    require(0 < params["UNIT.BasicAttackWindupSec"]["ms"] < interval,
            "InvalidTiming", "basic_attack", "windup must be shorter than attack interval")
    data["character"]["basic_attack"]["interval_ms"] = interval
    unlock, duration = p("SHOWDOWN.UnlockDelaySec"), p("SHOWDOWN.DurationSec")
    require(unlock + p("CAPTURE.SpraySec") <= duration
            and duration * 1000 <= 2147483647
            and p("TURF.DeliverSec") < p("TURF.EmblemLifeSec") < duration
            and p("TURF.CooldownSec") < duration and p("TURF.RespawnSec") < duration
            and p("TURF.MintShieldSec") < duration
            and 1 <= params["TURF.WinScore"] <= 9,
            "InvalidTiming", "TURF", "turf, delivery, emblem, respawn, shield and terminal clocks are inconsistent")
    require(1 <= params["TURF.SprayPoints"] <= 9 and 1 <= params["TURF.SprayPointCap"] <= 9
            and 0 < params["TURF.MintShieldMaxHPRatio"]["bp"] <= 10000,
            "NumericDomain", "TURF", "spray points, their cap and the mint shield share must be positive and bounded")
    for key in ("REGEN.OutOfCombatMaxHPRatioPerSec", "DORM.MaxHPRatioPerSec"):
        # A whole 0.001 share keeps every P2 maximum an exact 1e-6 P2 per millisecond rate.
        require(params[key]["bp"] > 0 and params[key]["bp"] % 10 == 0, "NumericDomain", key,
                "out-of-combat recovery must be a positive multiple of 0.001 of the maximum per second")
    require(p("AI.RetreatHPRatio") < p("AI.ResumeFarmHPRatio") <= p("AI.HighCampEntryHPRatio"),
            "InvalidPolicy", "AI", "retreat/resume/high-camp thresholds are inconsistent")
    require(p("AI.LowCampReserveHPRatio") <= p("AI.HighCampReserveHPRatio") < p("AI.HighCampEntryHPRatio"),
            "InvalidPolicy", "AI", "camp reserve thresholds are inconsistent")
    require(p("AI.RetryPolicy.InitialBackoffSec") <= p("AI.RetryPolicy.MaxBackoffSec"),
            "InvalidTiming", "AI.RetryPolicy", "backoff interval exceeds its cap")
    # D27 (#79): the leader circle always contains the leader and the minimum level exists.
    require(0 < p("LEADER.CircleMaxOffsetCm") <= p("LEADER.CircleRadiusCm")
            and params["LEADER.MinLevel"] <= data["progression"]["max_level"],
            "InvalidPolicy", "LEADER", "the circle must contain the leader and the level must exist")
    # #198 outer §5: the approved drops land at explicit field progress instants T (strictly increasing), each announced
    # AIRDROP.AnnounceLeadSec earlier and gone unclaimed AIRDROP.ExpireSec after landing, before the next announcement;
    # the last one is gone before the final field, which has no build reward target.
    segments = [quantity(value) for value in params["MATCH.FieldSegmentSec"]]
    require(len(segments) == TIMED_FIELD_SEGMENTS, "ArrayLength", "MATCH.FieldSegmentSec", "one length per timed field segment")
    timed_field = sum(segments)
    lands = [quantity(value) for value in params["AIRDROP.LandSec"]]
    lead, expire = p("AIRDROP.AnnounceLeadSec"), p("AIRDROP.ExpireSec")
    require(lead <= lands[0] and all(land + expire + lead <= after for land, after in zip(lands, lands[1:]))
            and lands[-1] + expire <= timed_field,
            "InvalidTiming", "AIRDROP", "drops must be announced after T=0, leave before the next announcement and before the final field")
    # #198 outer §5 camp markers: one reveal per timed field segment, CAMPMARK.RevealSec after its start.
    require(p("CAMPMARK.RevealSec") < min(segments), "InvalidTiming", "CAMPMARK.RevealSec",
            "a camp marker must be revealed inside its field segment")
    # D3 personal commissions: timed field segments FirstSegment..TIMED_FIELD_SEGMENTS, revealed with the camp markers.
    require(1 <= params["COMMISSION.FirstSegment"] <= TIMED_FIELD_SEGMENTS, "NumericDomain", "COMMISSION.FirstSegment",
            "commissions start in a timed field segment")
    require(0 < p("COMMISSION.MidRewardRatio") <= 1, "NumericDomain", "COMMISSION.MidRewardRatio",
            "the two-camp route pays a positive share of the full reward, never more")
    # Camp growth never lowers a reward, so the base reward bounds every offering segment's floored two-camp payout.
    require(params["COMMISSION.BaseXP"] * p("COMMISSION.MidRewardRatio") >= 1, "NumericDomain", "COMMISSION.MidRewardRatio",
            "the two-camp route must pay at least 1 XP after rounding down")
    # Mirrors the native catalog check: the full reward, grown to the camp-growth cap, must fit int64.
    checked_mul(params["COMMISSION.BaseXP"],
                10000 + params["CAMP.GrowthRewardXPRatioPerStage"]["bp"] * params["CAMP.GrowthMaxStage"], "COMMISSION.BaseXP")
    # #198 elements and reactions (CONTENT_AND_BALANCE §4.4).
    for key in ("COMBAT.FogRadiusCm", "COMBAT.ConductRadiusCm", "COMBAT.OverloadRadiusCm", "COMBAT.ShockSplashRadiusCm",
                "COMBAT.MethaneRadiusCm", "GROUND.PuddleRadiusCm", "GROUND.IceRadiusCm", "GROUND.FireRadiusCm",
                "GROUND.MiasmaRadiusCm", "GROUND.FieldRadiusCm"):
        require(p(key) > 0, "InvalidGeometry", key, "element and ground-state distances must be positive")
    require(p("COMBAT.BagKickCm") > 0, "InvalidGeometry", "COMBAT.BagKickCm", "a kicked bag slides a positive distance")
    # Phase 2C: a heavy move's commitment windows grow from a flight to a ground or self area to a locked target; passive
    # push resistance keeps a positive part of a push below a whole one, and rot cuts a shield at least as much as a heal.
    require(p("COMBAT.CommitProjectileSec") <= p("COMBAT.CommitGroundSec") <= p("COMBAT.CommitLockSec"), "InvalidTiming",
            "COMBAT.CommitLockSec", "the commitment windows grow from a flight to a ground area to a locked target")
    require(0 < p("COMBAT.PassivePushKeepFloor") < 1, "NumericDomain", "COMBAT.PassivePushKeepFloor",
            "passive push resistance keeps a positive part of a push")
    require(p("COMBAT.RotHealCut") <= p("COMBAT.RotShieldCut") < 1, "NumericDomain", "COMBAT.RotShieldCut",
            "rot cuts a new shield at least as much as a heal and never removes it whole")
    # Phase 2E: a press into a cooldown's or a hard control's last moments waits inside the 450 ms pre-input hold
    # (LDCombatPreInput::HoldWindowMs); a second copy of a card keeps a positive share of its numbers.
    for key in ("COMBAT.PreInputCooldownTailSec", "COMBAT.PreInputControlTailSec"):
        require(0 < p(key) < 0.45, "InvalidTiming", key, "a pre-input tail is positive and inside the 450 ms hold")
    # Phase 2E 连胜赌注 and 街头当身: a death keeps part of the layers; a blocked third punch slows, never stops.
    require(0 <= p("CARDS.GrowthDeathLoss") < 1 and 0 <= p("CARDS.GrowthPeakKeep") <= 1, "NumericDomain", "CARDS.GrowthDeathLoss",
            "a death loses part of the growth layers and keeps at most all of the peak")
    require(0 < p("CARDS.StanceCounterSlow") < 1, "NumericDomain", "CARDS.StanceCounterSlow", "a slow must keep something")
    require(0 < p("CARDS.DuplicateCopyShare") <= 1, "NumericDomain", "CARDS.DuplicateCopyShare",
            "a further copy of a card keeps a positive share of its numbers, never more than a whole one")
    for key in ("COMBAT.WetSlow", "COMBAT.ConductSlow", "COMBAT.ChillAttackSlow", "COMBAT.ChillMoveSlow", "COMBAT.RotHealCut",
                "COMBAT.FermentHealCut", "COMBAT.FrostbiteAttackSlow", "GROUND.IceAccelScale"):
        require(0 < p(key) < 1, "NumericDomain", key, "a slow or cut must be strictly between zero and one")
    require(p("GROUND.IceDisplacementScale") > 1, "NumericDomain", "GROUND.IceDisplacementScale", "ice only lengthens a move")
    for tick, life in (("COMBAT.RotTickSec", "COMBAT.RotSec"), ("GROUND.PuddleTickSec", "GROUND.PuddleSec"),
                       ("GROUND.FireTickSec", "GROUND.FireSec"), ("GROUND.MiasmaTickSec", "GROUND.MiasmaSec"),
                       ("GROUND.FieldTickSec", "GROUND.FieldSec")):
        require(p(tick) <= p(life), "InvalidTiming", tick, "a ticking element or ground state ticks inside its life")
    require(params["GROUND.MaxPerOwner"] <= params["GROUND.MaxTotal"] <= 40, "NumericDomain", "GROUND.MaxTotal",
            "the ground-state caps fit the observation bound of 40")
    # P4-D street props (the native PropParameters refuses the same).
    for key in ("PROP.HydrantWetRadiusCm", "PROP.OverloadRadiusCm", "PROP.CoolerIceRadiusCm", "PROP.CaptureClearCm",
                "PROP.DeliveryClearCm", "PROP.BridgeClearWidthCm", "PROP.LayoutKeepClearCm", "PROP.LayoutLaneClearCm"):
        require(p(key) > 0, "InvalidGeometry", key, "street prop distances must be positive")
    require(0 < p("PROP.PushThroughKeep") <= 1, "NumericDomain", "PROP.PushThroughKeep",
            "a push through a fragile prop keeps a positive share of its distance, never more than all of it")
    require(p("COMBAT.FogIntervalSec") <= p("COMBAT.FogSec"), "InvalidTiming", "COMBAT.FogIntervalSec",
            "fog pulses must fall inside the fog")
    require(params["COMBAT.OverloadBreachStacks"] <= params["COMBAT.BreachMaxStacks"], "NumericDomain",
            "COMBAT.OverloadBreachStacks", "overload cannot apply more breach stacks than the breach cap")
    require(p("AIRDROP.HealMaxHPRatio") > 0 and p("AIRDROP.Momentum") > 0
            and p("AIRDROP.MoveSpeedRatio") > 0 and p("AIRDROP.MoveSpeedSec") > 0,
            "InvalidPolicy", "AIRDROP", "healing, momentum and move-speed rewards must all be positive")
    # Phase 2D headline events and their shares: ordered ranges, a pick limit inside the Boss's orbs, a bounty assist inside
    # the assist window and an overflow that keeps at most the whole.
    require(params["OBJECTIVE.ArenaPointsMin"] <= params["OBJECTIVE.ArenaPointsMax"], "NumericDomain", "OBJECTIVE.ArenaPointsMin",
            "the arena winner's point range is ordered")
    require(params["REWARD.BountyPoints"] <= params["REWARD.BountyMaxPoints"], "NumericDomain", "REWARD.BountyMaxPoints",
            "the bounty pool payout range is ordered")
    require(p("REWARD.CatchupXPRatioPerLevel") <= p("REWARD.CatchupXPRatioMax"), "NumericDomain", "REWARD.CatchupXPRatioMax",
            "the catch-up XP step fits its cap")
    require(p("REWARD.BountyAssistWindowSec") <= p("REWARD.AssistWindowSec"), "InvalidTiming", "REWARD.BountyAssistWindowSec",
            "a bounty assist is an assist: its window fits the assist window")
    require(params["BOSS.OrbPickLimit"] <= max(1, params["BOSS.Orbs"]), "NumericDomain", "BOSS.OrbPickLimit",
            "the Boss orb pick limit fits its orbs")
    require(p("ORB.ScatterRadiusCm") > 0, "InvalidGeometry", "ORB.ScatterRadiusCm", "point orbs scatter a positive distance")
    require(params["CAMP.ActiveMinHigh"] + 4 * (params["CAMP.ActiveQuadrantUpper"] + params["CAMP.ActiveQuadrantLower"])
            <= params["CAMP.ActivePerSegment"], "NumericDomain", "CAMP.ActivePerSegment",
            "the active camp floors fit the active camp count")
    spray_ratchets = [quantity(v) for v in params["SHOWDOWN.SprayRatchetSec"]]
    require(0 < spray_ratchets[0] < spray_ratchets[1] < p("CAPTURE.SpraySec"),
            "InvalidTiming", "SHOWDOWN.SprayRatchetSec", "turf progress floors must ascend strictly inside the spray duration")
    milestones = [params[f"GROWTH.MilestoneTier{tier}Points"] for tier in (1, 2, 3)]
    require(0 < milestones[0] < milestones[1] < milestones[2], "NumericDomain", "GROWTH.MilestoneTier1Points",
            "the three milestone thresholds ascend strictly")
    require(0 < p("MILESTONE.LayersCapBaseRatio") <= p("MILESTONE.LayersCapMaxRatio") <= 1, "NumericDomain",
            "MILESTONE.LayersCapBaseRatio", "the layered-shield cap starts at or below its maximum")
    require(p("MILESTONE.MileageDistanceCm") > 0, "InvalidGeometry", "MILESTONE.MileageDistanceCm", "distance must be positive")
    require(2 <= params["MILESTONE.PickpocketStacks"] <= 9, "NumericDomain", "MILESTONE.PickpocketStacks",
            "a pickpocket needs a few stacks")
    _validate_pacing(data, timed_field)

    _validate_momentum(data)

    thresholds = [0]
    steep_from = params["XP.SteepFromLevel"]
    steep_extra = params["XP.SteepExtraPerLevel"]
    for level in range(1, data["progression"]["max_level"]):
        increment = checked_add(params["XP.BaseToNext"],
                                checked_mul(level - 1, params["XP.IncreasePerLevel"], "XP"), "XP")
        if level >= steep_from - 1:
            increment = checked_add(increment, checked_mul(level - (steep_from - 2), steep_extra, "XP"), "XP")
        if level >= params["XP.TailFromLevel"] - 1:
            increment = checked_add(increment, params["XP.TailExtraPerLevel"], "XP")
        thresholds.append(checked_add(thresholds[-1], increment, "XP"))
    require(data["progression"]["xp_thresholds"] == thresholds,
            "XPThresholds", "progression", "thresholds do not match the explicit XP parameters")
    require(p("CARDS.VocabWeight") >= 1 and p("SHOP.VocabWeight") >= 1,
            "NumericDomain", "CARDS.VocabWeight", "vocabulary draw weights cannot down-weight matching cards")
    require(0 < p("SKILL.NonAttackCostRatio") <= 1, "NumericDomain", "SKILL.NonAttackCostRatio",
            "a non-attack slot pays a positive part of its momentum cost")
    data["progression"]["xp_to_next"] = [b - a for a, b in zip(thresholds, thresholds[1:])]
    checked_add(params["REWARD.PlayerXP.Base"], checked_mul(level_steps, params["REWARD.PlayerXP.PerLevel"], "REWARD.PlayerXP"),
                "REWARD.PlayerXP")
    require(0 < p("REWARD.LevelGapXPMin") <= 1 <= p("REWARD.LevelGapXPMax"), "NumericDomain", "REWARD.LevelGapXP",
            "the level-gap XP factor must be clamped around 1")
    # #198 points: the opening grant and one grant per level-up to the cap stay inside int64; past the cap the k-th
    # overflow step needs GROWTH.MaxLevelPointsXP + (k - 1) x GROWTH.MaxLevelPointsXPStep more XP and grants
    # GROWTH.MaxLevelPoints (Phase 2D ladder).
    checked_add(params["GROWTH.OpeningPoints"], checked_mul(level_steps, params["GROWTH.PointsPerLevel"], "GROWTH.PointsPerLevel"),
                "GROWTH.OpeningPoints")
    # Spec §3.12: capacity grows one slot every CARDS.LevelsPerSlot levels; an offer shows CARDS.OfferSize distinct cards.
    require(params["CARDS.OfferSize"] <= len(data["cards"]), "CardPool", "CARDS.OfferSize", "an offer needs distinct cards")
    require(params["CARDS.CapacityBase"] + (data["progression"]["max_level"] - 1) // params["CARDS.LevelsPerSlot"] <= 32,
            "CardCapacity", "CARDS.CapacityBase", "the workshop capacity stays within the build wire")
    require(quantity(params["DAMAGE.FactorTechCap"]) > 1, "NumericDomain", "DAMAGE.FactorTechCap",
            "the technical cap sits above one")
    # Spec §3.13: the rest shop stocks SHOP.CardSlots cards (SHOP.VocabCardSlots of them by the
    # SHOP.VocabWeight weighting); the shelf travels as one fixed array.
    require(params["SHOP.VocabCardSlots"] <= params["SHOP.CardSlots"], "ShopShelf", "SHOP.VocabCardSlots",
            "the weighted card slots are some of the card slots")
    require(params["SHOP.CardSlots"] <= 8, "ShopShelf", "SHOP.CardSlots",
            "the shelf stays within the owner view")
    require(params["SHOP.CardSlots"] <= len(data["cards"]), "ShopShelf", "SHOP.CardSlots", "a shelf shows distinct cards")

    monsters = rows_by_id(data["camps"]["monsters"], "monsters")
    require({monster["tier"] for monster in monsters.values()} == CAMP_TIERS and all(sum(m["tier"] == tier for m in monsters.values()) == 3 for tier in CAMP_TIERS),
            "CampTiers", "monsters", "exactly three species per camp tier (Low, Mid, High, Upper, Elite, Ancient) are required")
    # #97 camp growth: a camp life takes stage min(MaxStage, floor(spawn time / StageSec)) at spawn and keeps it; the
    # native stage is one byte. Scaled values stay integral in their stored units (P2, bp) at the cap.
    max_stage = params["CAMP.GrowthMaxStage"]
    camp_cards = sum(1 for card in data["cards"] if card.get("camp"))
    require(max(params["CAMP." + tier + "Cards"] for tier in ("Mid", "High", "Upper", "Elite", "Ancient")) <= camp_cards,
            "CampCards", "CAMP", "every camp tier draws its cards from the camp cards without repeats")
    require(1 <= params["CAMP.GrowthStagesPerSegment"] <= max_stage <= 255, "NumericDomain", "CAMP.Growth",
            "camp growth needs a positive stage length and 1..255 stages")
    # App Spec §5: Upper, Elite and Ancient camps first stand in these timed field segments (1-based); before that their
    # anchors stand as High camps.
    for key in ("CAMP.UpperOpenSegment", "CAMP.EliteOpenSegment", "CAMP.AncientOpenSegment"):
        require(1 <= params[key] <= TIMED_FIELD_SEGMENTS, "NumericDomain", key, "a camp tier opens in one of the timed field segments")
    for key in ("CAMP.GrowthHPRatioPerStage", "CAMP.GrowthAttackRatioPerStage", "CAMP.GrowthRewardXPRatioPerStage"):
        checked_add(10000, checked_mul(params[key]["bp"], max_stage, key), key)
    checked_mul(params["CAMP.GrowthResistPerStage"]["p2"], max_stage, "CAMP.GrowthResistPerStage")
    for monster in monsters.values():
        path = monster["id"]
        require(quantity(monster["hp"]) > 0 and quantity(monster["attack"]) > 0,
                "NumericDomain", path, "monster HP/attack must be positive")
        require(quantity(monster["collision_radius"]) > 0
                and quantity(monster["attack_range"]) >= quantity(monster["collision_radius"]) + p("UNIT.CollisionRadiusCm")
                and quantity(monster["leash_radius"]) > quantity(monster["attack_range"]),
                "InvalidGeometry", path, "invalid collision/attack/leash geometry")
        # A camp member perceives out to its leash, and TraceSight, built at VISION.RadiusCm, supplies its candidates; a
        # wider perception faults the camp decision at runtime (#97), so the data is refused here instead.
        require(quantity(monster["leash_radius"]) <= p("VISION.RadiusCm"), "InvalidGeometry", path,
                "camp perception (leash radius) exceeds VISION.RadiusCm, the sight range that supplies its candidates")
        interval = ceil_fraction(1000 / quantity(monster["attack_speed"]), path)
        require(monster["attack_windup"]["ms"] < interval, "InvalidTiming", path, "windup exceeds attack interval")
        for field in ("hp_regen", "ap", "crit_chance"):
            require(quantity(monster[field]) == 0, "UnsupportedMonster", path,
                    f"{field} requires a different monster handler contract")
        checked_mul(monster["count_per_camp"], monster["reward_xp"], path)
        monster["attack_interval_ms"] = interval
        monster["perception_radius"] = dict(monster["leash_radius"])
    for tier in CAMP_TIERS:
        pool = [m for m in monsters.values() if m["tier"] == tier]
        for field in ("count_per_camp", "reward_xp"):
            require(all(m[field] == pool[0][field] for m in pool), "CampPool", tier,
                    f"same-tier species must share {field}")
        for m in pool:
            s = m["skill"]
            display_text(s["name"],m["id"]+".skill.name",False)
            require(1 <= s["every"] <= 100 and 1 <= s["pulses"] <= 3 and s["angle"] <= 180
                    and s["pulse_angle"] <= 120 and 0 < quantity(s["range"]) <= quantity(m["leash_radius"])
                    and quantity(s["ratio"]) * s["pulses"] <= Fraction(9, 4)
                    and s["evolve_stage"] <= 255 and s["echo_stage"] <= 255,
                    "MonsterSkill", m["id"], "invalid skill cadence, shape or total damage budget")
    # D26 (#79): the 画饼老板 Boss is one roaming body: its own block, not a camp tier.
    boss = data["boss"]
    require(boss["id"] not in monsters, "DuplicateId", "boss", "the Boss is not a camp monster")
    require(quantity(boss["hp"]) > 0 and quantity(boss["attack"]) > 0, "NumericDomain", "boss", "Boss HP/attack must be positive")
    require(quantity(boss["collision_radius"]) == p("UNIT.CollisionRadiusCm")
            and quantity(boss["attack_range"]) >= quantity(boss["collision_radius"]) + p("UNIT.CollisionRadiusCm")
            and quantity(boss["aggro_radius"]) > quantity(boss["attack_range"]),
            "InvalidGeometry", "boss", "invalid Boss collision/attack/aggro geometry")
    require(boss["attack_windup"]["ms"] < boss["attack_interval"]["ms"], "InvalidTiming", "boss", "windup exceeds attack interval")
    require(p("STAT.MoveSpeed.Min") <= quantity(boss["move_speed"]) <= p("STAT.MoveSpeed.Max"),
            "NumericDomain", "boss", "Boss move speed outside the move speed clamp")
    # #198 outer §5: the Boss appears once at field T=appear_at and leaves unkilled at T=leave_at, never in the final field.
    require(quantity(boss["appear_at"]) < quantity(boss["leave_at"]) <= timed_field, "InvalidTiming", "boss",
            "the Boss must appear before it leaves, and leave before the final field")
    placements = rows_by_id(data["camps"]["placements"], "camps", "anchor_id")
    require(all(row["monster_id"] in monsters for row in placements.values()),
            "InvalidReference", "camps", "unknown monster reference")
    require({monsters[row["monster_id"]]["tier"] for row in placements.values()} == CAMP_TIERS,
            "CampTiers", "camps", "every camp tier must be placed")
    # Camp markers never pick the previous segment's camp, so each marked tier needs at least two camps.
    for tier in ("High", "Elite"):
        require(sum(monsters[row["monster_id"]]["tier"] == tier for row in placements.values()) >= 2,
                "CampTiers", "camps", f"camp markers need at least two {tier} camps")
    _validate_build_envelope(data)


# Spec §10/§11 (P6): mid-field objectives, respawn, hotspots, camp affixes and hidden things. Every timed rule must fit its
# field segment.
DAILY_MAX_CANDIDATES = 4


def _validate_pacing(data, timed_field):
    params = data["parameters"]
    p = lambda key: quantity(params[key])
    segment = min(quantity(value) for value in params["MATCH.FieldSegmentSec"])
    start, lead = p("OBJECTIVE.StartSec"), p("OBJECTIVE.AnnounceLeadSec")
    require(lead <= start and start + p("OBJECTIVE.FlagWindowSec") <= segment and start + p("OBJECTIVE.ArenaSec") <= segment,
            "InvalidTiming", "OBJECTIVE", "an objective is announced inside its segment and ends before the segment does")
    require(p("OBJECTIVE.FlagSpraySec") < p("OBJECTIVE.FlagWindowSec"), "InvalidTiming", "OBJECTIVE.FlagSpraySec",
            "a mini flag must be sprayable inside its window")
    require(params["LIFE.SpawnChoiceCount"] <= 4, "InvalidPolicy", "LIFE.SpawnChoiceCount", "the death screen shows at most four spots")
    require(2 <= params["DAILY.VoteCandidates"] <= DAILY_MAX_CANDIDATES, "InvalidPolicy", "DAILY.VoteCandidates",
            "a vote offers a real choice that fits the vote stage")
    require(p("DAILY.VoteSec") < min(p("REST.OpeningBuildSec"), p("REST.BuildSec")), "InvalidTiming", "DAILY.VoteSec",
            "the vote closes inside every planning window, leaving time to react")
    require(p("DAILY.TyphoonWarnSec") < p("DAILY.TyphoonIntervalSec") and p("DAILY.SwapWarnSec") < p("DAILY.SwapIntervalSec"),
            "InvalidTiming", "DAILY", "a periodic hotspot is announced inside its own interval")
    require(p("DAILY.PotatoRespawnSec") < p("DAILY.PotatoFuseSec") and p("DAILY.HideRevealSec") > 0,
            "InvalidTiming", "DAILY", "a bomb is handed out again before the next one's fuse runs out")
    require(p("DAILY.TetherReachCm") <= p("DAILY.TetherLengthCm"), "InvalidGeometry", "DAILY.TetherReachCm",
            "a tie forms with its rope slack, never already past its length")
    require(p("DAILY.BountyKillScoreScale") >= 1 and params["DAILY.GrowMaxStacks"] >= 1, "NumericDomain", "DAILY",
            "a bounty never shrinks the kill score and growth stacks at least once")
    for key in ("DAILY.IceBrakeScale", "DAILY.IceAccelScale", "DAILY.TyphoonProjectileTurn", "DAILY.PotatoDamage",
                "DAILY.FreeSkillCooldownCut", "DAILY.FreeSkillHPCost", "DAILY.GrowPerKill", "DAILY.BumperDashCooldownCut", "DAILY.PinballBounceRatio", "DAILY.PinballTransferRatio",
                "AFFIX.AuditTelegraphCut"):
        require(0 < p(key) < 1, "NumericDomain", key, "a cut or kept share stays strictly between zero and one")
    require(p("AFFIX.TeambuildXPScale") >= 1, "NumericDomain", "AFFIX", "an affix reward never shrinks the base reward")
    require(0 < p("EXPLORE.PeddlerEarliestSec") <= p("EXPLORE.PeddlerLatestSec")
            and p("EXPLORE.PeddlerLatestSec") + p("EXPLORE.PeddlerStaySec") <= timed_field,
            "InvalidTiming", "EXPLORE.Peddler", "the dealer appears and leaves inside the timed field")
    require(p("STAT.MoveSpeed.Min") <= p("EXPLORE.PeddlerMoveSpeed") <= p("STAT.MoveSpeed.Max"), "NumericDomain",
            "EXPLORE.PeddlerMoveSpeed", "the dealer moves inside the move speed clamp")
    require(p("EXPLORE.LockerChannelSec") < p("EXPLORE.LockerStaySec"), "InvalidTiming", "EXPLORE.LockerChannelSec",
            "a locker can be opened while it is out")
    require(0 < p("EXPLORE.LockerEarliestSec") <= p("EXPLORE.LockerLatestSec")
            and p("EXPLORE.LockerLatestSec") + p("EXPLORE.LockerStaySec") <= timed_field,
            "InvalidTiming", "EXPLORE.Locker", "every locker comes out and leaves inside the timed field")
    # Phase 2B match loop: the escort fits its segment, the dock and dummy bands are ordered, the hotspot rows name cards.
    require(start + p("OBJECTIVE.EscortSec") <= segment, "InvalidTiming", "OBJECTIVE.EscortSec", "the escort ends inside its segment")
    require(p("OBJECTIVE.ArenaMinOpenSec") < p("OBJECTIVE.ArenaSec"), "InvalidTiming", "OBJECTIVE.ArenaMinOpenSec",
            "the arena's 收人 window ends before it closes")
    require(p("OBJECTIVE.EscortDockMinCm") < p("OBJECTIVE.EscortDockMaxCm"), "InvalidGeometry", "OBJECTIVE.EscortDock",
            "the escort dock band is ordered")
    require(p("OBJECTIVE.EscortDockPushMinCm") <= p("OBJECTIVE.EscortDockPushMaxCm"), "InvalidGeometry", "OBJECTIVE.EscortDockPush",
            "the escort dock push range is ordered")
    require(p("REST.DummyMinCm") < p("REST.DummyMaxCm"), "InvalidGeometry", "REST.Dummy", "the rest dummy band is ordered")
    card_ids = {row["id"] for row in data["cards"]}
    hotspots = [row["hotspot"] for row in params["AI.HotspotCards"]]
    require(len(hotspots) == len(set(hotspots)), "DuplicateId", "AI.HotspotCards", "one row per hotspot")
    for row in params["AI.HotspotCards"]:
        require(set(row["cards"]) <= card_ids and row["cards"] == sorted(set(row["cards"])) and (row["cards"] or row["vocab"]),
                "InvalidReference", "AI.HotspotCards", "a hotspot row weighs sorted catalog cards or vocabulary keys")


def _validate_momentum(data):
    """Momentum, combo and the skill terms (CONTENT_AND_BALANCE §3.3-§3.6)."""
    params = data["parameters"]
    p = lambda key: quantity(params[key])
    top = p("MOMENTUM.Max")
    require(0 < p("MOMENTUM.Start") <= top, "NumericDomain", "MOMENTUM", "the start must lie in (0, max]")
    for key in ("MOMENTUM.CombatPerSec", "MOMENTUM.IdleReturnPerSec", "MOMENTUM.BasicPerRefInterval", "MOMENTUM.SkillHit",
                "MOMENTUM.Reaction", "AIRDROP.Momentum"):
        require(0 < p(key) <= top, "NumericDomain", key, "a momentum income must be positive and fit the bar")
    require(params["MOMENTUM.BasicRefIntervalSec"]["ms"] > 0, "NumericDomain", "MOMENTUM.BasicRefIntervalSec",
            "the reference interval must be positive")
    ratios = [quantity(value) for value in params["COMBO.StepRatios"]]
    require(all(ratio > 0 for ratio in ratios), "NumericDomain", "COMBO.StepRatios", "every combo step deals damage")
    require(params["SKILL.CooldownFloorSec"]["ms"] > 0, "NumericDomain", "SKILL.CooldownFloorSec", "the floor must be positive")
    # The Q/W/E slot skeletons: each slot's shortest reuse holds above the technical floor, the ace's native empowerment
    # only grows its shape, and 战术专精 shortens the cooldown it keeps.
    for slot in "QWE":
        require(params[f"SKILL.{slot}MinReuseSec"]["ms"] >= params["SKILL.CooldownFloorSec"]["ms"], "NumericDomain",
                f"SKILL.{slot}MinReuseSec", "a slot's shortest reuse cannot undercut the technical cooldown floor")
    require(p("SKILL.AceShapeScale") >= 1, "NumericDomain", "SKILL.AceShapeScale", "the ace's native empowerment only grows its shape")
    require(1 <= p("SKILL.WallLengthCap") <= 10, "NumericDomain", "SKILL.WallLengthCap",
            "a wall's area may grow its whole length up to this share of its composed length, never shorten it")
    require(0 < p("SKILL.NonAttackCooldownRatio") <= 1, "NumericDomain", "SKILL.NonAttackCooldownRatio",
            "战术专精 keeps a positive part of the cooldown")
    # The auto-empower experiment (EMPOWER.*): its price fits under its threshold, both fit the bar, and its shapes only grow.
    require(0 < p("EMPOWER.Cost") <= p("EMPOWER.Threshold") <= top, "NumericDomain", "EMPOWER",
            "the empower cost fits under its threshold and the threshold fits the bar")
    require(0 < p("EMPOWER.CombatPerSec") <= top, "NumericDomain", "EMPOWER.CombatPerSec",
            "the experiment's combat gain must be positive and fit the bar")
    require(p("EMPOWER.ShapeScale") >= 1 and p("EMPOWER.ElementRotDurationScale") >= 1 and p("EMPOWER.ConeAngleScale") >= 1,
            "NumericDomain", "EMPOWER",
            "an empowered shape or rot never shrinks")


def _validate_build_envelope(data):
    # Every attribute clamps to its catalog bounds in the projection (#112 §4), so stat points are never refused;
    # what remains is that every damage or shield term stays inside int64 at the extreme attributes.
    params = data["parameters"]
    max_ad = params["STAT.AD.Max"]["p2"]
    max_ap = params["STAT.AP.Max"]["p2"]
    max_hp = params["STAT.MaxHP.Max"]["p2"]
    max_resist = params["STAT.Resist.Max"]["p2"]
    top_level = data["progression"]["max_level"]

    def top_factor(key):
        return checked_add(10000, checked_mul(top_level - 1, params[key]["bp"], key), key)

    factor = top_factor("SKILL.GrowthPerLevel")
    blank_factor = top_factor("SKILL.BlankDamageGrowthPerLevel")
    grow = lambda amount, path, scale=factor: checked_mul(amount, scale, path) // 10000
    checked_add(grow(params["COMBAT.BurnPerSec"]["p2"], "COMBAT.BurnPerSec"),
                checked_mul(max_ap, params["COMBAT.BurnAPRatioPerSec"]["bp"], "COMBAT.BurnAPRatioPerSec") // 10000, "COMBAT.BurnPerSec")
    # #198 reaction R = Base + (L - 1) x PerLevel + APRatio x AP; it never grows with G.
    reaction = checked_add(params["COMBAT.ReactionBase"]["p2"],
                           checked_mul(top_level - 1, params["COMBAT.ReactionPerLevel"]["p2"], "COMBAT.ReactionPerLevel"),
                           "COMBAT.ReactionBase")
    checked_add(reaction, checked_mul(max_ap, params["COMBAT.ReactionAPRatio"]["bp"], "COMBAT.ReactionAPRatio") // 10000,
                "COMBAT.ReactionAPRatio")
    deliveries = {row["id"] for row in data["abilities"]}
    for row in (*data["abilities"], *data["cards"], *data["recipes"]):
        for effect in all_effects(row):
            base = effect["base"]["p2"] if "base" in effect else 0
            blank_damage = row["id"] in deliveries and effect["op"] == "damage"
            base = grow(base, row["id"], blank_factor if blank_damage else factor)
            if effect["op"] == "timed_stat_bonus":
                for stat in effect.get("stats", {}).values():
                    for storage in ("p2", "bp"):
                        if storage in stat:
                            grow(stat[storage], row["id"])
            if effect["op"] in ("damage", "shield", "empower_basic", "zone_damage"):
                numerator = checked_mul(base, 10000, row["id"])
                numerator = checked_add(numerator, checked_mul(max_ap, effect["ap_ratio"]["bp"], row["id"]), row["id"])
                if "ad_ratio" in effect:
                    numerator = checked_add(numerator, checked_mul(max_ad, effect["ad_ratio"]["bp"], row["id"]), row["id"])
                if "resist_ratio" in effect:
                    numerator = checked_add(numerator, checked_mul(max_resist, effect["resist_ratio"]["bp"], row["id"]), row["id"])
                if effect["op"] == "damage":
                    checked_add(numerator, checked_mul(max_hp, effect["max_hp_ratio"]["bp"], row["id"]), row["id"])
            if effect["op"] == "brace":
                # The release is the grown base plus its share of the grown record cap.
                limit = grow(effect["limit"]["p2"], row["id"])
                checked_add(checked_mul(base, 10000, row["id"]),
                            checked_mul(limit, effect["record_ratio"]["bp"], row["id"]), row["id"])


def _wire_fraction(value, path):
    keys(value, {"numerator", "denominator"}, path)
    numerator = integer(value["numerator"], path, INT64_MIN)
    denominator = integer(value["denominator"], path, 1)
    result = Fraction(numerator, denominator)
    require(result.numerator == numerator and result.denominator == denominator,
            "WireShape", path, "rational pair must be reduced with positive denominator")
    return result


def _vector(value, path):
    keys(value, {"x", "y", "z"}, path)
    return tuple(_wire_fraction(value[axis], f"{path}.{axis}") for axis in ("x", "y", "z"))


def _world_box(row, path):
    minimum, maximum = _vector(row["min_cm"], path), _vector(row["max_cm"], path)
    require(all(a <= b for a, b in zip(minimum, maximum)) and minimum[0] < maximum[0] and minimum[1] < maximum[1],
            "InvalidGeometry", path, "invalid world bounds")
    return minimum, maximum


def validate_world(raw):
    from DemoWorld import validate_payload

    return validate_payload(raw)


def parse_world_contract(raw, world_raw):
    from DemoWorld import SCHEMA_VERSION as world_schema, PROJECTION_REVISION as world_projection

    try:
        text = raw.decode("ascii")
    except UnicodeDecodeError as error:
        raise ContentError("WorldContract", WORLD_CONTRACT, "expected ASCII generated contract") from error
    pattern = (r'#pragma once\r?\n'
               r'#define LD_DEMO_WORLD_SCHEMA_VERSION ([1-9][0-9]*)\r?\n'
               r'#define LD_DEMO_WORLD_PROJECTION_REVISION ([1-9][0-9]*)\r?\n'
               r'#define LD_DEMO_WORLD_PAYLOAD_SHA256 TEXT\("([0-9a-f]{64})"\)\r?\n')
    match = re.fullmatch(pattern, text)
    require(match is not None, "WorldContract", WORLD_CONTRACT, "missing, extra or malformed contract fields")
    schema, projection, digest = match.groups()
    require(int(schema) == world_schema and int(projection) == world_projection,
            "WorldContract", WORLD_CONTRACT, "unsupported world revision")
    require(digest == sha256(world_raw), "WorldIntegrity", WORLD_OUTPUT, "actual payload bytes do not match world contract")
    return {"schema_version": int(schema), "projection_revision": int(projection), "sha256": sha256(raw)}


def validate_world_references(data, world, anchors):
    refs = data["world"]
    require(refs["map_id"] == world["map_id"], "InvalidReference", "world.map_id", "different world identity")
    expected = {"Spawn": refs["spawn_ids"], "Camp": refs["camp_ids"], "Capture": [refs["capture_id"]]}
    for kind, identities in expected.items():
        require(len(set(identities)) == len(identities), "DuplicateId", kind, "repeated anchor reference")
        require(set(identities) == {identity for identity, row in anchors.items() if row["kind"] == kind},
                "InvalidReference", kind, "missing, extra or wrong-kind world anchor")
    # Spec §10.4/§11.3: spawn choice draws distinct spawn anchors; lockers draw distinct locker anchors.
    require(data["parameters"]["LIFE.SpawnChoiceCount"] <= len(refs["spawn_ids"]), "InvalidReference", "LIFE.SpawnChoiceCount",
            "spawn choice needs that many distinct spawn anchors")
    lockers = sum(row["kind"] == "Locker" for row in anchors.values())
    require(data["parameters"]["EXPLORE.LockerCount"] <= lockers, "InvalidReference", "EXPLORE.LockerCount",
            "stocked lockers need that many locker anchors")
    placements = rows_by_id(data["camps"]["placements"], "camps", "anchor_id")
    require(set(placements) == set(refs["camp_ids"]), "InvalidReference", "camps", "camp placement set differs from world")
    monsters = rows_by_id(data["camps"]["monsters"], "monsters")
    for identity, row in placements.items():
        # A camp may place a smaller tier than its anchor was drawn for; the surplus member homes stay unused.
        require(len(anchors[identity]["members"]) >= monsters[row["monster_id"]]["count_per_camp"],
                "WorldAnchors", identity, "fewer member homes than the placed tier's members")


def definition_to_wire(identity):
    definition_id(identity, "DefinitionId")
    return identity.encode("ascii").ljust(64, b"\0")


def definition_from_wire(raw):
    require(type(raw) is bytes and len(raw) == 64 and b"\0" in raw,
            "WireShape", "DefinitionId", "expected 64 bytes with a terminator")
    head, _, padding = raw.partition(b"\0")
    require(not any(padding), "WireShape", "DefinitionId", "nonzero padding")
    try:
        identity = head.decode("ascii")
    except UnicodeDecodeError as error:
        raise ContentError("WireShape", "DefinitionId", "non-ASCII definition") from error
    return definition_id(identity, "DefinitionId")


def digest_to_wire(digest):
    require(type(digest) is str and HEX_PATTERN.fullmatch(digest) is not None,
            "WireShape", "CatalogDigest", "expected 64 lowercase hexadecimal characters")
    return bytes.fromhex(digest)


def digest_from_wire(raw):
    require(type(raw) is bytes and len(raw) == 32, "WireShape", "CatalogDigest", "expected 32 raw bytes")
    return raw.hex()


@dataclass(frozen=True)
class Catalog:
    data: Mapping[str, object]
    definitions: Mapping[str, Mapping[str, object]]
    field_projection: Mapping[str, tuple[str, ...]]

    def definition(self, identity):
        definition_id(identity, "DefinitionId")
        require(identity in self.definitions, "UnknownId", identity, "definition is not enabled in this catalog")
        return self.definitions[identity]

    def parameter(self, identity):
        require(identity in self.data["parameters"], "UnknownParameter", identity, "parameter is not declared")
        return self.data["parameters"][identity]


@dataclass(frozen=True)
class Compilation:
    catalog: Catalog
    outputs: Mapping[Path, bytes]
    inputs: Mapping[Path, bytes]
    digest: bytes
    bundle_kind: str = "content"


@dataclass(frozen=True)
class AuthorCompilation:
    catalog: Catalog
    inputs: Mapping[Path, bytes]


def content_contract_bytes(payload_digest, catalog_digest):
    raw_digest = digest_to_wire(catalog_digest)
    return (
        "#pragma once\n"
        f"#define LD_DEMO_CONTENT_SCHEMA_VERSION {SCHEMA_VERSION}\n"
        f"#define LD_DEMO_CONTENT_HANDLER_REVISION {HANDLER_REVISION}\n"
        f"#define LD_DEMO_CONTENT_PROJECTION_REVISION {PROJECTION_REVISION}\n"
        f'#define LD_DEMO_CONTENT_PAYLOAD_SHA256 TEXT("{payload_digest}")\n'
        f'#define LD_DEMO_CATALOG_SHA256 TEXT("{catalog_digest}")\n'
        "#define LD_DEMO_CATALOG_DIGEST_BYTES {" + ", ".join(f"0x{byte:02x}" for byte in raw_digest) + "}\n"
    ).encode("ascii")


def _sort_definitions(data, fields):
    prefixes = {}
    arrays = [(f"content.{key}", data[key], "id") for key in ("abilities", "stats", "display")]
    arrays.extend((("content.camps.monsters", data["camps"]["monsters"], "id"),
                   ("content.camps.placements", data["camps"]["placements"], "anchor_id"),
                   ("content.world.spawn_ids", data["world"]["spawn_ids"], None),
                   ("content.world.camp_ids", data["world"]["camp_ids"], None)))
    for path, rows, key in arrays:
        identity_for = (lambda row: row[key]) if key is not None else (lambda row: row)
        order = [identity_for(row) for row in rows]
        rows.sort(key=identity_for)
        indices = {identity_for(row): index for index, row in enumerate(rows)}
        for index, identity in enumerate(order):
            prefixes[f"{path}[{index}]"] = f"{path}[{indices[identity]}]"
    for source, destinations in fields.items():
        mapped = []
        for destination in destinations:
            for old, new in prefixes.items():
                if destination == old or destination.startswith(old + "."):
                    destination = new + destination[len(old):]
                    break
            mapped.append(destination)
        fields[source] = tuple(mapped)


def project_author(schema, author, fields=None):
    """The typed projection of a validated author document."""
    return schema.project(deepcopy(author), fields={} if fields is None else fields)


def compile_author(root=ROOT):
    root = Path(root)
    inputs = {relative: read_bytes(root, relative) for relative in AUTHOR_INPUT_PATHS}
    author = parse_json(inputs[CONTENT_SOURCE], CONTENT_SOURCE)
    require(type(author) is dict and type(author.get("identity")) is dict
            and type(author["identity"].get("approval")) is dict
            and author["identity"]["approval"].get("status") == "approved",
            "ApprovalRequired", CONTENT_SOURCE, "production content requires an explicit reviewed decision")
    schema = AuthorSchema(parse_json(inputs[SCHEMA_SOURCE], SCHEMA_SOURCE))
    schema.validate(author)
    ids = parse_json(inputs[IDS_SOURCE], IDS_SOURCE)
    validate_native_ids(root, ids)
    fields = {}
    data = project_author(schema, author, fields)
    require(data["identity"]["schema_version"] == SCHEMA_VERSION
            and data["identity"]["handler_revision"] == HANDLER_REVISION
            and data["identity"]["projection_revision"] == PROJECTION_REVISION,
            "ContractRevision", CONTENT_SOURCE, "compiler and author revisions differ")
    collections = validate_definitions(data, ids)
    validate_numbers(data)
    _sort_definitions(data, fields)
    validate_integer_tree(data, "compiled content")
    data = canonical(data)
    definitions = {row["id"]: freeze(row) for rows in collections.values() for row in rows}
    catalog = Catalog(freeze(data), MappingProxyType(definitions), MappingProxyType(fields))
    for relative, raw in inputs.items():
        require(read_bytes(root, relative) == raw, "InputsChanged", relative, "author input changed during validation")
    return AuthorCompilation(catalog, MappingProxyType(inputs))


def compile_content(root=ROOT):
    from DemoWorld import compile_world

    root = Path(root)
    author = compile_author(root)
    generated_world = compile_world(root, author)
    inputs = dict(generated_world.inputs)
    for relative, expected in generated_world.outputs.items():
        raw = read_bytes(root, relative)
        inputs[relative] = raw
    world, anchors = validate_world(inputs[WORLD_OUTPUT])
    world_contract = parse_world_contract(inputs[WORLD_CONTRACT], inputs[WORLD_OUTPUT])
    validate_world_references(author.catalog.data, world, anchors)
    for relative, expected in generated_world.outputs.items():
        require(inputs[relative] == expected, "StaleWorldOutput", relative,
                "world bytes differ from the sole approved author/schema producer; run SyncDemoWorldData.py")
    data = canonical(author.catalog.data)
    content_raw = encode(data)
    manifest = canonical({
        "format": "lockdown-demo-content",
        "schema_version": SCHEMA_VERSION,
        "handler_revision": HANDLER_REVISION,
        "projection_revision": PROJECTION_REVISION,
        "author_schema_sha256": sha256(inputs[SCHEMA_SOURCE]),
        "native_ids_sha256": sha256(inputs[IDS_SOURCE]),
        "native_contract_sha256": sha256(inputs[NATIVE_IDS]),
        "display_sha256": sha256(encode(data["display"])),
        "content": {"file": "demo_content.json", "sha256": sha256(content_raw)},
        "world": {"file": "world.json", "sha256": sha256(inputs[WORLD_OUTPUT]), "contract": world_contract},
    })
    manifest_raw = encode(manifest)
    digest = sha256(manifest_raw)
    outputs = {
        CONTENT_OUTPUT: content_raw,
        CONTENT_CONTRACT: content_contract_bytes(sha256(content_raw), digest),
        MANIFEST_OUTPUT: manifest_raw,
    }
    for relative, raw in inputs.items():
        require(read_bytes(root, relative) == raw, "InputsChanged", relative,
                "input changed while its projection was being validated")
    return Compilation(author.catalog, MappingProxyType(outputs), MappingProxyType(inputs), digest_to_wire(digest))


def build_outputs(root=ROOT):
    return compile_content(root).outputs


def check_outputs(root, outputs):
    require(set(outputs) == set(OUTPUT_PATHS) and all(type(raw) is bytes for raw in outputs.values()),
            "OutputShape", root, "expected the complete generated byte set")
    for relative in OUTPUT_PATHS:
        expected = outputs[relative]
        path = Path(root) / relative
        require(path.is_file() and path.read_bytes() == expected, "StaleOutput", relative,
                "missing or different bytes; regenerate from approved inputs")


def verify_runtime_files(root, expected_digest):
    """File integrity only. Does not certify handlers, assets, approval or playable state."""
    root = Path(root)
    expected_hex = digest_from_wire(expected_digest)
    manifest_raw = read_bytes(root, MANIFEST_OUTPUT)
    require(sha256(manifest_raw) == expected_hex, "CatalogIntegrity", MANIFEST_OUTPUT, "root digest mismatch")
    manifest = parse_json(manifest_raw, MANIFEST_OUTPUT)
    keys(manifest, {"format", "schema_version", "handler_revision", "projection_revision", "author_schema_sha256",
                    "native_ids_sha256", "native_contract_sha256", "display_sha256", "content", "world"}, "manifest")
    require(manifest["format"] == "lockdown-demo-content", "CatalogIntegrity", "manifest", "wrong format")
    for key, expected in (("schema_version", SCHEMA_VERSION), ("handler_revision", HANDLER_REVISION),
                          ("projection_revision", PROJECTION_REVISION)):
        integer(manifest[key], key, expected, expected)
    for key in ("author_schema_sha256", "native_ids_sha256", "native_contract_sha256", "display_sha256"):
        digest_to_wire(manifest[key])
    keys(manifest["content"], {"file", "sha256"}, "manifest.content")
    keys(manifest["world"], {"file", "sha256", "contract"}, "manifest.world")
    require(manifest["content"]["file"] == "demo_content.json" and manifest["world"]["file"] == "world.json",
            "CatalogIntegrity", "manifest", "unexpected payload path")
    require(manifest_raw == encode(canonical(manifest)), "NonCanonical", MANIFEST_OUTPUT, "manifest bytes are not canonical")
    content_raw = read_bytes(root, CONTENT_OUTPUT)
    world_raw = read_bytes(root, WORLD_OUTPUT)
    for section, raw in (("content", content_raw), ("world", world_raw)):
        require(manifest[section]["sha256"] == sha256(raw), "CatalogIntegrity", section, "payload bytes changed")
    world_contract = parse_world_contract(read_bytes(root, WORLD_CONTRACT), world_raw)
    require(exact_equal(manifest["world"]["contract"], world_contract),
            "WorldIntegrity", WORLD_CONTRACT, "world contract bytes or revisions changed")
    require(read_bytes(root, CONTENT_CONTRACT) == content_contract_bytes(sha256(content_raw), expected_hex),
            "CatalogIntegrity", CONTENT_CONTRACT, "generated content contract changed")
    content = parse_json(content_raw, CONTENT_OUTPUT)
    validate_integer_tree(content, "content")
    require(type(content) is dict and "display" in content
            and manifest["display_sha256"] == sha256(encode(content["display"])),
            "CatalogIntegrity", "display", "display projection differs")
    validate_world(world_raw)
    return expected_digest

"""A14 element inventory: which abilities, branches and cards apply elements, lay ground states or read reactions.

Reads SourceData/Demo/content.json only (no engine). Run from the repository root:
    python -B docs/research/gameplay/reconstruction/batch-02/A14/element_inventory.py
Writes element_inventory.json next to this script and prints a summary.
"""
import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[6]
OUT = pathlib.Path(__file__).with_name("element_inventory.json")

ELEMENT_OPS = {"burn": "fire", "wet": "water", "electrify": "shock", "chill": "chill", "rot": "rot"}
GROUND_OPS = {"ground_state", "dash_ice", "zone", "zone_burn", "channel_cone"}
ELEMENT_CARD_OPS = {
    "skill_element", "element_aura", "element_duration", "burn_cap", "reaction_element", "reaction_factor",
    "reaction_haste", "reaction_momentum", "fuel_the_fire", "rogue_works", "skate_blade", "dash_ice",
    "ground_relocate", "double_stall", "ground_growth", "spellblade_echo", "burn_burst",
}


def ops_in(node):
    found = []
    if isinstance(node, dict):
        if "op" in node:
            found.append(node)
        for value in node.values():
            found.extend(ops_in(value))
    elif isinstance(node, list):
        for value in node:
            found.extend(ops_in(value))
    return found


def summarize(effects):
    elements, grounds, other = set(), set(), set()
    for effect in ops_in(effects):
        op = effect["op"]
        if op in ELEMENT_OPS:
            elements.add(ELEMENT_OPS[op])
        # Branch patches that switch an element on a delivery (S06 3B1 return, S18 3A2 echo, N2 3A2 carried element).
        if op == "set" and effect.get("field") == "electrify" and effect.get("value") is True:
            elements.add("shock")
        if op == "set" and effect.get("field") == "carry_element" and effect.get("value") is True:
            elements.add("last_applied")
        if op in GROUND_OPS:
            grounds.add(effect.get("kind") or effect.get("ground") or op)
        if op in ELEMENT_CARD_OPS:
            other.add(op)
    return sorted(elements), sorted(grounds), sorted(other)


def main():
    content = json.loads((ROOT / "SourceData/Demo/content.json").read_text(encoding="utf-8"))
    abilities = []
    for ability in content["abilities"]:
        base_elements, base_grounds, _ = summarize(ability["effects"])
        row = {"id": ability["id"], "native_element": ability.get("element"), "hit_type": ability.get("hit_type"),
               "opening": ability.get("opening"), "base_elements": base_elements, "base_grounds": base_grounds,
               "branches": {}}
        for rank, data in ability.get("ranks", {}).items():
            elements, grounds, _ = summarize(data.get("patches", []))
            if elements or grounds:
                row["branches"][rank] = {"elements": elements, "grounds": grounds}
        abilities.append(row)
    cards = []
    for card in content["cards"]:
        elements, grounds, other = summarize(card.get("effects", []))
        vocab = card.get("vocab", [])
        if elements or grounds or other or {"element", "reaction", "ground"} & set(vocab):
            cards.append({"id": card["id"], "form": card.get("form"), "type": card.get("type"), "vocab": vocab,
                          "elements": elements, "grounds": grounds, "ops": other,
                          "drop_weight": card.get("drop_weight")})
    native = [a for a in abilities if a["native_element"] not in (None, "none")]
    branch_only = [a for a in abilities if a["native_element"] in (None, "none") and a["branches"]]
    summary = {
        "abilities": len(abilities),
        "native_element_abilities": [a["id"] for a in native],
        "opening_native_element_abilities": [a["id"] for a in native if a["opening"]],
        "element_free_abilities_with_element_branch": {a["id"]: a["branches"] for a in branch_only},
        "abilities_without_any_element_path": [a["id"] for a in abilities if a["native_element"] in (None, "none")
                                               and not any(v["elements"] for v in a["branches"].values())],
        "ground_sources": {a["id"]: {"base": a["base_grounds"], **{k: v["grounds"] for k, v in a["branches"].items() if v["grounds"]}}
                           for a in abilities if a["base_grounds"] or any(v["grounds"] for v in a["branches"].values())},
        "element_related_cards": len(cards),
        "medals": [c["id"] for c in cards if c["form"] == "medal"],
    }
    OUT.write_text(json.dumps({"summary": summary, "abilities": abilities, "cards": cards}, ensure_ascii=False, indent=1),
                   encoding="utf-8")
    print(json.dumps(summary, ensure_ascii=False, indent=1))
    for card in cards:
        print(card["id"], card["form"], card["vocab"], card["ops"], card["drop_weight"])


if __name__ == "__main__":
    main()

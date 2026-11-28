"""A14 phase 2: reaction-rule and momentum-cap model (evidence level L2: deterministic offline timeline, not native).

One attacker fights a cluster of targets that stay within 180 cm of each other (FFA brawl or camp) for 60 s. Skills cast
whenever ready, basics swing on their own timer (windups and movement ignored). Element rules follow
CONTENT_AND_BALANCE §4.4 (one held element per target, 0.5 s reaction lock, burn = fire while a layer lives).

Rule variants:
  CUR  current rules: a tier-III medal adds its fixed secondary; dual-element hits react on themselves.
  NSDh the same keyed on one hit (a bounce back to the same target is a new hit and may detonate).
  NSDh the same keyed on one hit (a bounce back to the same target is a new hit and may detonate).
  NSD  "one release never detonates itself": elements one release (or swing) brought do not react with each other on a
       target (the later one is dropped);
       the tier-III secondary is removed.
  R1   NSD + resonance spread: a tier-III hit also lays its primary element on the other targets.
  R2   NSD + resonance ground: a tier-III hit leaves a 2.5 s ground of its element under the primary (host cooldown 4 s);
       the primary stands in it for its first 1.0 s (ticks every 0.5 s), others never.
  R3   NSD + resonance detonator: a reaction this host triggers also detonates every other target that holds an element.
Momentum options (reaction income only; under the auto-empower experiment derived reactions give 0):
  M0 every own-hit reaction gives 10 (+15 with Y04); M1 at most once per action (a release or a swing);
  M2 only when the consumed element came from another action; M12 both.
Candidate values (2.5 s ground, 4 s host cooldown, 180 cm) are proposals for review, not approved numbers.
Run from the repository root:
    python -B docs/research/gameplay/reconstruction/batch-02/A14/framework_model.py
Writes framework_model.json next to this script.
"""
import json
import pathlib

OUT = pathlib.Path(__file__).with_name("framework_model.json")
DT = 0.05
DURATION = 60.0
LOCK = 0.5
MARK = 4.0
BURN = 3.0
REACT_MOMENTUM, Y04_MOMENTUM = 10, 15
# Empower-mode base income: EMPOWER.CombatPerSec 2.5 + basic ~7.5/s + MOMENTUM.SkillHit 5 per target (max 3).
COMBAT_PER_SEC, BASIC_PER_SEC, SKILL_HIT, SKILL_HIT_TARGETS, EMPOWER_COST = 2.5, 7.5, 5, 3, 50

# Reaction: (primary multiple of R, element left on the target). Pairs are unordered.
REACTIONS = {
    frozenset(("fire", "water")): ("fog", 1.0, None), frozenset(("fire", "shock")): ("overload", 1.5, None),
    frozenset(("fire", "chill")): ("melt", 2.0, None), frozenset(("fire", "rot")): ("methane", 1.5, "fire"),
    frozenset(("water", "shock")): ("conduct", 1.5, None), frozenset(("water", "chill")): ("freeze", 1.0, None),
    frozenset(("water", "rot")): ("ferment", 1.0, "rot"), frozenset(("shock", "chill")): ("shatter", 1.0, None),
    frozenset(("shock", "rot")): ("corrode", 1.0, None), frozenset(("chill", "rot")): ("frostbite", 1.0, None),
}
SECONDARY = {"fire": "shock", "water": "shock", "shock": "water", "chill": "water", "rot": "fire"}

# Representative builds (existing content). Skill: cd, elements in order, hits all targets or the primary, medal tier.
BUILDS = {
    "B1 本体麻Ⅲ + 攻速0.75": {"attack_speed": 0.75, "body": ("shock", 3), "skills": []},
    "B1' 本体麻Ⅲ + 攻速1.5 + Y04": {"attack_speed": 1.5, "body": ("shock", 3), "skills": [], "y04": True},
    "B2 反应师 S09/S10/N1": {"attack_speed": 0.75, "body": None, "skills": [
        {"name": "S09", "cd": 4.9, "elements": ["water"], "all": True},
        {"name": "S10", "cd": 4.9, "elements": ["shock"], "all": False, "bounces": 2},
        {"name": "N1", "cd": 4.2, "elements": ["chill"], "all": True}]},
    "B6 S10 3A1 单独（弹射）": {"attack_speed": 0.75, "body": None, "skills": [
        {"name": "S10-3A1", "cd": 4.9, "elements": ["fire", "shock"], "all": False, "bounces": 2}]},
    "B3 S09 3A2 + S10 3A1": {"attack_speed": 0.75, "body": None, "skills": [
        {"name": "S09-3A2", "cd": 4.9, "elements": ["water", "shock"], "all": True},
        {"name": "S10-3A1", "cd": 4.9, "elements": ["fire", "shock"], "all": False, "bounces": 2}]},
    "B4 S22 湿Ⅲ（范围）+ S10": {"attack_speed": 0.75, "body": None, "skills": [
        {"name": "S22", "cd": 5.6, "elements": ["water"], "all": True, "tier": 3},
        {"name": "S10", "cd": 4.9, "elements": ["shock"], "all": False}]},
    "B5 S22 冻（勋章）+ S10 麻Ⅲ（引爆手）": {"attack_speed": 0.75, "body": None, "skills": [
        {"name": "S22", "cd": 5.6, "elements": ["chill"], "all": True},
        {"name": "S10", "cd": 4.9, "elements": ["shock"], "all": False, "tier": 3, "bounces": 2}]},
}
# Reactions whose splash also strikes the other targets of the cluster (multiple of R); conduct strikes only wet ones and
# consumes their wet (CONTENT_AND_BALANCE §4.4).
SPLASH = {"overload": 1.0, "methane": 1.0, "conduct": 1.0}


class Target:
    def __init__(self):
        self.element, self.until, self.action, self.hit, self.lock = None, 0.0, None, None, -1.0


def run(build, rule, momentum, targets):
    bodies = [Target() for _ in range(targets)]
    stats = {"reactions_primary": 0, "reactions": 0, "r_units": 0.0, "react_momentum": 0.0, "grounds": 0,
             "ground_seconds": 0.0}
    paid_actions = set()
    serial = [0]
    grounds = []  # [element, start, end, next_tick]
    host_ready = {}

    def new_id():
        serial[0] += 1
        return serial[0]

    def grant(action, setter_action, derived):
        if derived:
            return
        if momentum in ("M1", "M12") and action in paid_actions:
            return
        if momentum in ("M2", "M12") and setter_action == action:
            return
        paid_actions.add(action)
        stats["react_momentum"] += REACT_MOMENTUM + (Y04_MOMENTUM if build.get("y04") else 0)

    def react(index, held, incoming, action, setter_action, now, derived, detonator):
        name, multiple, left = REACTIONS[frozenset((held, incoming))]
        body = bodies[index]
        stats["reactions"] += 1
        stats["reactions_primary"] += index == 0
        stats["r_units"] += multiple
        body.element = left
        body.until = now + (MARK if left == "rot" else BURN)
        body.action, body.hit, body.lock = action, None, now + LOCK
        grant(action, setter_action, derived)
        if name in SPLASH:
            for other_index, other in enumerate(bodies):
                if other_index == index:
                    continue
                if name == "conduct":
                    if other.element != "water" or other.until <= now:
                        continue
                    other.element = None
                stats["r_units"] += SPLASH[name]
        if rule == "R3" and detonator:
            for other_index, other in enumerate(bodies):
                if other_index == index or other.element is None or other.until <= now or other.lock > now:
                    continue
                if other.element == incoming:
                    continue
                react(other_index, other.element, incoming, action, other.action, now, derived, False)

    def apply(index, element, action, hit, now, derived=False, detonator=False):
        body = bodies[index]
        held = body.element if body.until > now else None
        if held is None or held == element:
            body.element, body.until = element, now + (BURN if element == "fire" else MARK)
            if held is None:
                body.action, body.hit = action, hit  # a refresh keeps who brought it first
            return True
        if now < body.lock:
            return False
        # NSDh keys on the hit (the weaker reading); every other rule keys on the release. Elements a reaction chain writes
        # (Y05, methane fire, ferment rot, R3 detonations) go through react() directly and are exempt.
        if rule == "NSDh" and body.hit == hit:
            return False
        if rule not in ("CUR", "NSDh") and body.action == action:
            return False  # one release never detonates what it brought itself
        react(index, held, element, action, body.action, now, derived, detonator)
        return True

    def hit_with(index, elements, tier, action, now):
        hit = new_id()
        landed = False
        for element in elements:
            landed |= apply(index, element, action, hit, now, detonator=tier >= 3)
        if tier >= 3 and elements:
            primary = elements[0]
            if rule == "CUR" and landed:
                apply(index, SECONDARY[primary], action, hit, now)
            elif rule == "R1" and index == 0:
                for other in range(1, targets):
                    apply(other, primary, action, new_id(), now)
            elif rule == "R2" and index == 0 and host_ready.get(action_host[0], 0.0) <= now:
                host_ready[action_host[0]] = now + 4.0
                grounds.append([primary, now, now + 2.5, now + 0.5])
                stats["grounds"] += 1

    skills = [dict(s, ready=0.0) for s in build["skills"]]
    next_basic, step, now = 0.0, 0, 0.0
    action_host = [None]
    base_income = 0.0
    pending = []
    while now < DURATION:
        for due in [p for p in pending if p[0] <= now]:
            pending.remove(due)
            hit_with(due[1], due[2], due[3], due[4], now)
        for skill in skills:
            if skill["ready"] <= now:
                skill["ready"] = now + skill["cd"]
                action = new_id()
                action_host[0] = skill["name"]
                hit_targets = range(targets) if skill["all"] else range(1)
                for index in hit_targets:
                    hit_with(index, skill["elements"], skill.get("tier", 1), action, now)
                # S10 chain: every 0.15 s a bounce to the next unbounced target, else back to the first (same release).
                for bounce in range(skill.get("bounces", 0)):
                    index = bounce + 1 if bounce + 1 < targets else 0
                    pending.append((now + 0.15 * (bounce + 1), index, skill["elements"], skill.get("tier", 1), action))
                base_income += SKILL_HIT * min(len(hit_targets), SKILL_HIT_TARGETS)
        if next_basic <= now:
            next_basic = now + 1.0 / build["attack_speed"]
            step = step % 3 + 1
            action = new_id()
            action_host[0] = "body"
            if build["body"] and step >= 2:
                element, tier = build["body"]
                hit_with(0, [element], tier, action, now)
        for ground in grounds:
            element, start, end, tick = ground
            if start <= now < end:
                stats["ground_seconds"] += DT
            if tick <= now < end and now - start <= 1.0:
                ground[3] = tick + 0.5
                apply(0, element, ("ground", start), new_id(), now, derived=True)
        now += DT
    base_income += (COMBAT_PER_SEC + BASIC_PER_SEC) * DURATION
    per_sec = {k: round(v / DURATION, 3) for k, v in stats.items()}
    income = (base_income + stats["react_momentum"]) / DURATION
    per_sec["seconds_per_empower"] = round(EMPOWER_COST / income, 2)
    per_sec["react_share_of_momentum"] = round(stats["react_momentum"] / (base_income + stats["react_momentum"]), 2)
    return per_sec


def main():
    import sys
    sys.stdout.reconfigure(encoding="utf-8")
    rows = []
    for build_name, build in BUILDS.items():
        for targets in (1, 3):
            for rule in ("CUR", "NSDh", "NSD", "R1", "R2", "R3"):
                for momentum in ("M0", "M1", "M2", "M12"):
                    rows.append({"build": build_name, "targets": targets, "rule": rule, "momentum": momentum,
                                 **run(build, rule, momentum, targets)})
    OUT.write_text(json.dumps(rows, ensure_ascii=False, indent=1), encoding="utf-8")
    print("build | n | rule | M0 react/s (primary) | R/s | grounds live s/s | react momentum/s M0 M1 M2 M12 | s/empower M0 M12")
    for build_name in BUILDS:
        for targets in (1, 3):
            for rule in ("CUR", "NSDh", "NSD", "R1", "R2", "R3"):
                by = {r["momentum"]: r for r in rows if r["build"] == build_name and r["targets"] == targets and r["rule"] == rule}
                m0 = by["M0"]
                print(f"{build_name} | {targets} | {rule} | {m0['reactions']} ({m0['reactions_primary']}) | {m0['r_units']} | "
                      f"{m0['ground_seconds']} | {by['M0']['react_momentum']} {by['M1']['react_momentum']} "
                      f"{by['M2']['react_momentum']} {by['M12']['react_momentum']} | {m0['seconds_per_empower']} "
                      f"{by['M12']['seconds_per_empower']}")


if __name__ == "__main__":
    main()

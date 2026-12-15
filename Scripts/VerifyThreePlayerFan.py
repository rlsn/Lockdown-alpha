"""Validate authority flight steps and recipient presentation from RunThreePlayerFan.ps1."""
import json
import math
import re
import sys
from collections import defaultdict
from pathlib import Path

folder = Path(sys.argv[1])
requested_speed = float(sys.argv[2]) if len(sys.argv) > 2 else None
catalog = json.loads((folder / "FanCatalog.json").read_text(encoding="utf-8-sig"))
skill = next(row for row in catalog["abilities"] if row["id"] == "craft_q_directional")

def centimeters(value):
    if value["unit"] != "cm":
        raise ValueError(f"Expected centimetres, got {value}")
    return value["numerator"] / value["denominator"]

reach = centimeters(skill["target"]["range"])
# The fan fixture has no speed cards. Its optional Niagara override must not change the release.
flight = skill["target"]["projectile_speed"]
if flight["unit"] != "cm/s":
    raise ValueError(f"Expected centimetres per second, got {flight}")
speed = flight["numerator"] / flight["denominator"]
basic_reach = centimeters(catalog["parameters"]["UNIT.BasicAttackRangeCm"])
roles = ("Host", "Client1", "Client2")
errors = []

def check(condition, message):
    if not condition:
        errors.append(message)

def events(role):
    rows = []
    for line in (folder / (role + ".log")).read_text(encoding="utf-8-sig", errors="replace").splitlines():
        event = re.search(r"\bLD_FAN_(\w+) (.*)", line)
        if not event:
            continue
        fields = dict(re.findall(r"(\w+)=(X=[-\d.]+ Y=[-\d.]+ Z=[-\d.]+|\S+)", event[2]))
        fields["event"] = event[1]
        rows.append(fields)
    return rows

def xy(row, field):
    return tuple(map(float, re.findall(r"[XY]=([-\d.]+)", row[field])))

def xyz(row, field):
    return tuple(map(float, re.findall(r"[XYZ]=([-\d.]+)", row[field])))

def identity(value):
    return value.replace("-", "").upper()

check(math.isclose(reach, 800), f"Expected unmodified directional skill reach 800 cm, catalog says {reach}")
check(math.isclose(basic_reach, 250), f"Expected base basic attack reach 250 cm, catalog says {basic_reach}")
views = {role: events(role) for role in roles}
ids = {identity(json.loads((folder / (role + ".json")).read_text(encoding="utf-8-sig"))["entity"]): role for role in roles}
arena = views["Host"]
launch = [r for r in arena if r["event"] == "LAUNCH"]
batches = defaultdict(list)
steps = defaultdict(list)
endings = defaultdict(list)
for row in arena:
    if row["event"] == "STEP":
        steps[row["flight"]].append(row)
    if row["event"] in ("END", "CONTACT"):
        endings[row["flight"]].append(row)
for row in launch:
    batches[(int(row["t"]), ids.get(identity(row["owner"]), "unknown"))].append(row)
check(len(launch) == 18 and len({r["flight"] for r in launch}) == 18, "Expected exactly eighteen distinct launches")
check(len(batches) == 6, "Expected six casts")
shots = []
round_hits = defaultdict(list)
for index, ((start, owner), volley) in enumerate(sorted(batches.items())):
    trial = index // 2
    ready = next((r for r in views.get(owner, []) if r["event"] == "READY" and int(r["round"]) == trial), None)
    if not ready:
        errors.append(f"{owner}: missing setup for round {trial}")
        continue
    authored = float(ready["authored"])
    check(authored > 0 and (requested_speed is None or math.isclose(authored, requested_speed)), f"{owner}: authored speed {authored}")
    check(math.isclose(float(ready["basicrange"]), basic_reach, abs_tol=.1), f"{owner}: unexpected current basic attack reach")
    check(abs(float(ready["hudrange"]) - reach) <= .5, f"{owner}: HUD skill reach must equal authored skill reach {reach}")
    check(len(volley) == 3, f"{owner} at {start}: fan count")
    angles = []
    for row in volley:
        key = row["flight"]
        direction = xy(row,"dir")
        angles.append(math.degrees(math.atan2(direction[1], direction[0])))
        origin = xy(row,"origin")
        check(math.isclose(float(row["speed"]), speed, abs_tol=.01) and math.isclose(float(row["range"]), reach, abs_tol=.1), f"{key}: flight configuration")
        end = endings[key]
        check(len(end) == 1, f"{key}: expected exactly one outcome")
        if not end:
            continue
        end = end[0]
        path = steps[key]
        check(bool(path), f"{key}: missing steps")
        previous = origin
        for step in path:
            a,b = xy(step,"from"),xy(step,"to")
            check(math.dist(previous,a) < .1, f"{key}: discontinuous path")
            previous = b
            length = math.dist(a,b)
            elapsed = int(step["dt"])
            check(length <= float(row["speed"])*elapsed/1000+.1, f"{key}: excessive step")
            if step is not path[-1]:
                check(abs(length-float(row["speed"])*elapsed/1000)<.1, f"{key}: step speed")
            delta = (b[0]-a[0],b[1]-a[1])
            check(abs(delta[0]*direction[1]-delta[1]*direction[0]) < .03*length+.1, f"{key}: direction changed")
        victim = ids.get(identity(end.get("victim","")), "")
        if victim:
            round_hits[trial].append((owner,victim,int(end["t"])))
        else:
            check(abs(float(end.get("flown",0))-reach) < .1, f"{key}: miss did not travel to max range")
        shots.append(dict(trial=trial, owner=owner, flight=key, start=start, heading=direction, speed_cm_s=float(row["speed"]), range_cm=float(row["range"]), steps=len(path), finish=int(end["t"]), outcome=end["event"], victim=victim, distance=round(math.dist(origin,xy(end,"at")),2)))
    if len(angles)==3:
        check(all(abs((angles[i+1]-angles[i])%360-37.5)<1.2 for i in (0,1)), f"{owner}: fan angles")
check(not round_hits[0], "Crossing volleys must miss all bodies")
check(sorted((a,b) for a,b,_ in round_hits[1]) == [("Client1","Host"),("Host","Client1")], "Round one requires mutual hits")
if len(round_hits[1]) == 2:
    check(abs(round_hits[1][0][2]-round_hits[1][1][2]) <= 150, "Mutual hits more than 150 ms apart")
    check(all(r["distance"] > basic_reach for r in shots if r["trial"] == 1 and r["victim"]),
          "The mutual skills should actually hit beyond basic attack reach")
check({a for a,_,_ in round_hits[2]}=={"Client1","Client2"} and all(b=="Host" for _,b,_ in round_hits[2]), "Concentrated fire must reach Host from both clients")
# The authority supplies a contact-time centre. With stationary duelists the recipient
# must still be on that spot when the burst appears and then move in the card direction.
mutual = [row for row in shots if row["trial"] == 1 and row["victim"]]
focus = [row for row in shots if row["trial"] == 2 and row["victim"]]
check(len(focus) >= 3 and len({r["finish"] for r in focus}) < len(focus), "No overlapping fan contacts in focused fire")
pull = folder.name.endswith("-Pull")
expected_assets = {"NS_Perfect_Projectile1"}
launch_frames = {r["flight"]: r["frame"] for r in launch}
server_contacts = [r for r in arena if r["event"] == "CONTACT"]
views_summary = {}
for role, rows in views.items():
    bursts = [r for r in rows if r["event"]=="BURST"]
    contacts = [r for r in rows if r["event"]=="IMPACT"]
    retired = [r for r in rows if r["event"]=="RETIRE"]
    check(len(contacts)==len(bursts)==sum(map(len,round_hits.values())), f"{role}: missing or extra bursts")
    check(len(retired) == len(contacts) == len(server_contacts), f"{role}: missing impact retirement")
    for r, contact in zip(retired, server_contacts):
        # Vision publishes after all substeps. A flight consumed in its launch frame has no authorized handle.
        same_frame = launch_frames[contact["flight"]] == contact["frame"]
        check((r["handle"] == "0"*32) == same_frame and r["existed"] == ("0" if same_frame else "1"),
              f"{role}: unexpected flight authorization or missing proxy for {contact['flight']}")
        check(r["hidden"]=="1" and not any(draw["event"]=="DRAW" and draw["handle"]==r["handle"] and int(draw["frame"])>int(r["frame"]) for draw in rows), f"{role}: consumed projectile reappeared")
    draws = [r for r in rows if r["event"]=="DRAW"]
    # The emitter origin offsets its internal motion, even when its speed differs from the authorized path.
    core_speeds = {r["round"]: float(r["authored"]) for r in rows if r["event"] == "READY"}
    for draw in draws:
        core = core_speeds.get(draw["round"])
        age = float(draw["age"])
        offset = math.dist(xyz(draw, "at"), xyz(draw, "head"))
        check(core is not None and abs(offset - core * age) <= .1 + core * .000005,
              f"{role}: flight core detached from observed head at frame {draw['frame']}")
    seen_assets = {r.get("asset", "") for r in draws}
    check(seen_assets == expected_assets, f"{role}: drawn flight assets {seen_assets}, expected {expected_assets}")
    miss_handles = {r["handle"] for r in draws if r["round"]=="0"}
    origins = [xy(r, "origin") for _, volley in sorted(batches.items())[:2] for r in volley]
    moving_handles = {r["handle"] for r in draws if r["round"] == "0" and origins
                      and min(math.dist(xy(r, "head"), origin) for origin in origins) > 5.}
    check(bool(moving_handles), f"{role}: no missed flight was drawn away from its release point")
    check(len(miss_handles)==6, f"{role}: did not render six independent crossing projectiles")
    check(not any(r["handle"] in miss_handles for r in draws if r["round"]!="0"), f"{role}: missed projectile survived into next volley")
    signed_motion = []
    shifts=[]
    for hit,burst in zip(contacts,bursts):
        check(hit["frame"]==burst["frame"] and hit["body"]=="1" and burst["asset"]=="NS_Perfect_Shot_Impact1" and burst["attached"]=="0" and math.dist(xyz(hit,"centre"),xyz(burst,"at"))<.1, f"{role}: expected detached burst at presented body centre")
        frame=int(hit["frame"])
        poses=[r for r in rows if r["event"]=="POSE" and r["handle"]==hit["handle"]]
        before=[r for r in poses if int(r["frame"]) < frame]
        after=[r for r in poses if frame < int(r["frame"]) <= frame+15]
        if len(signed_motion) < len(mutual):
            # Match the two stationary victims by their distinct contact centres.
            contacts_on_server = [r for r in arena if r["event"] == "CONTACT" and r["flight"] in {m["flight"] for m in mutual}]
            contact = min(contacts_on_server, key=lambda r: math.dist(xy(r, "centre"), xy(hit, "authority")))
            direction = next(m["heading"] for m in mutual if m["flight"] == contact["flight"])
            at = xy(hit,"centre")
            check(math.dist(xy(hit,"authority"),at)<4, f"{role}: mutual burst arrived after victim left contact position")
            following = [r for r in poses if r["round"] == "1" and int(r["frame"]) > frame]
            displacements = [sum((v-a)*d for v,a,d in zip(xy(r,"centre"),at,direction)) for r in following]
            travelled = max(((-d if pull else d) for d in displacements), default=0)
            check(travelled>15, f"{role}: victim failed to move {'toward' if pull else 'away from'} shooter after mutual impact")
            signed_motion.append(round(-travelled if pull else travelled,2))
        if before and after:
            shifts.append(round(max(math.dist(xy(hit,"centre"),xy(r,"centre")) for r in after),2))
    check(any(s>15 for s in shifts), f"{role}: displacement after contact was not observed")
    views_summary[role]=dict(bursts=len(bursts),retired=len(retired),motion_cm=shifts, mutual_signed_motion_cm=signed_motion, crossing_rendered=len(miss_handles), crossing_moved=len(moving_handles), flight_assets=sorted(seen_assets))
result=dict(passed=not errors, skill_range_cm=reach, basic_range_cm=basic_reach, shots=shots, views=views_summary, errors=errors)
(folder/"FanVerification.json").write_text(json.dumps(result,indent=2), encoding="utf-8")
print(json.dumps(dict(views=views_summary,errors=errors),indent=2))
sys.exit(bool(errors))

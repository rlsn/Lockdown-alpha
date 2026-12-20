"""Compares the aim smoke stills (Artifacts/AimSmoke, CaptureAimPreview.ps1 -Smoke) with the accepted set.

The accepted set (Artifacts/AimSmoke-Accepted, this machine's, never committed) is what a person last looked at and took
(CaptureAimPreview.ps1 -AcceptSmoke). A still that moved further than two runs of the same build move (the animated
indicator's run-to-run noise, measured in Artifacts/ux-candidates/aim-vfx-redesign/perf/README.md) is reported as changed,
with a heat map beside it, so an unintended change (an icon replaced, a reaction gone) is seen before hand-off.
Each aim mark is also compared on its own: the probe writes the screen box of every mark it laid beside the still
(<stem>.marks.json, {"marks": [{"kind", "threat", "box": [x0, y0, x1, y1]}]} in fractions of the frame), -AcceptSmoke keeps
it with the accepted still, and inside each accepted box the mean colour (hue, saturation, value) and the edge energy (mean
luminance gradient) must stay within MARK_LIMITS. A whole-frame mean hides one mark's hue swap or a mark gone; a box does
not. A different number or kind of marks, or a box moved, is a change as well.
A still may carry a mask (<stem>.mask.json beside it in the current run, {"box": [x0, y0, x1, y1]} in fractions of the
frame): the probe writes one around a reaction burst whose particles are random per run, and that box is left out of the
difference. The burst's presence is checked by the probe itself (the reaction cell fails without its layers).
Exit code 0: no still changed (or no accepted set yet); 2: a still changed or went missing.
"""

import argparse
import json
import sys
from pathlib import Path

import numpy
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
# A still changed: its mean absolute difference over the channels (0..255) or the share (%) of pixels off by more than 48 on
# some channel is over its limit, about twice what two runs of one build show (2026-12-20: the action bar mean 0.3 / 0 %; the
# deliveries, with monsters walking and water moving, mean 2.0-2.7 / 1.0-1.7 %; the fog, a live effect, 7.7 / 11 %).
LIMITS = {"icons": (1.5, 0.5), "21_reaction": (16.0, 24.0)}
DEFAULT_LIMIT = (5.5, 3.5)


def limit(name):
    return next((value for prefix, value in LIMITS.items() if name.lower().startswith(prefix)), DEFAULT_LIMIT)


# One mark's region changed: the mean colour's hue (degrees, judged only where both are coloured), saturation and value
# (0..1), and the edge energy's relative change. Measured 2026-12-20 over five smoke runs of one build (the five delivery
# stills, 12 marks, 10 pairs), the largest run-to-run moves were hue 2.5 (the locked unit idling), saturation .018,
# value .0087 and edge .070 (the living filament's phase); the limits sit at about 1.7 to 2 times those. On the same
# stills, recolouring the brightest 8 % of a box between the own and the threat ink fails 12 of 12 marks and replacing
# it by the box's median (a mark gone) 10 of 12 (the two that pass: the directional corridor and the targeted skill's
# range ring, whose thin lines are a small share of their large boxes).
MARK_LIMITS = {"hue": 5.0, "saturation": 0.035, "value": 0.018, "edge": 0.12}
# A box that moved this far (fraction of the frame) is a different mark, not noise.
MARK_MOVE = 0.01
# Hue is only compared when both mean colours are at least this saturated (a grey's hue is noise).
HUE_MIN_SATURATION = 0.08


def region_stats(pixels, box):
    """Mean colour as hue (degrees), saturation and value, and the mean luminance gradient of one box of an RGB still."""
    height, width = pixels.shape[:2]
    x0, y0, x1, y1 = box
    part = pixels[max(0, int(y0 * height)):min(height, int(y1 * height) + 1), max(0, int(x0 * width)):min(width, int(x1 * width) + 1)]
    if part.shape[0] < 3 or part.shape[1] < 3:
        return None
    part = part.astype(numpy.float64) / 255.0
    red, green, blue = part[..., 0].mean(), part[..., 1].mean(), part[..., 2].mean()
    high, low = max(red, green, blue), min(red, green, blue)
    chroma = high - low
    if chroma <= 1e-9:
        hue = 0.0
    elif high == red:
        hue = 60.0 * (((green - blue) / chroma) % 6)
    elif high == green:
        hue = 60.0 * ((blue - red) / chroma + 2)
    else:
        hue = 60.0 * ((red - green) / chroma + 4)
    luminance = part @ numpy.array([0.2126, 0.7152, 0.0722])
    edge = float(numpy.abs(numpy.diff(luminance, axis=0)).mean() + numpy.abs(numpy.diff(luminance, axis=1)).mean())
    return {"hue": hue, "saturation": chroma / high if high > 0 else 0.0, "value": high, "edge": edge}


def mark_deltas(before, after):
    """How far one mark region moved in each measure (hue only between two coloured regions)."""
    hue = 0.0
    if min(before["saturation"], after["saturation"]) >= HUE_MIN_SATURATION:
        hue = abs(before["hue"] - after["hue"]) % 360
        hue = min(hue, 360 - hue)
    edge = abs(before["edge"] - after["edge"]) / max(before["edge"], after["edge"], 1e-3)
    return {"hue": hue, "saturation": abs(before["saturation"] - after["saturation"]),
            "value": abs(before["value"] - after["value"]), "edge": edge}


def marks_of(folder, still):
    sidecar = folder / (Path(still).stem + ".marks.json")
    return json.loads(sidecar.read_text(encoding="utf-8"))["marks"] if sidecar.is_file() else None


def compare_marks(a, b, accepted_marks, current_marks):
    """The per-mark verdict: (reason or None, one row per mark with its deltas)."""
    if current_marks is None:
        return "no marks written beside the still", []
    def kinds(marks):
        return sorted((m["kind"], m["threat"]) for m in marks)
    if kinds(accepted_marks) != kinds(current_marks):
        return f"marks {[(m['kind'], m['threat']) for m in accepted_marks]} -> {[(m['kind'], m['threat']) for m in current_marks]}", []
    # The carrier's order of equal marks (a fan's landings) may differ between runs: each accepted mark takes the nearest
    # unclaimed current one of its kind.
    free, pairs = list(current_marks), []
    for old in accepted_marks:
        same = [m for m in free if m["kind"] == old["kind"] and m["threat"] == old["threat"]]
        new = min(same, key=lambda m: max(abs(p - q) for p, q in zip(old["box"], m["box"])))
        free.remove(new)
        pairs.append((old, new))
    rows, reason = [], None
    for index, (old, new) in enumerate(pairs):
        if max(abs(p - q) for p, q in zip(old["box"], new["box"])) > MARK_MOVE:
            reason = reason or f"mark {index} moved {old['box']} -> {new['box']}"
            continue
        before, after = region_stats(a, old["box"]), region_stats(b, old["box"])
        if before is None or after is None:
            continue
        deltas = mark_deltas(before, after)
        over = [name for name, value in deltas.items() if value > MARK_LIMITS[name]]
        rows.append({"mark": index, **{name: round(value, 4) for name, value in deltas.items()}})
        if over:
            reason = reason or f"mark {index} {', '.join(over)}"
    return reason, rows


def mask_of(current, still, shape):
    """The pixels compared: all of them, or all but the still's masked box."""
    keep = numpy.ones(shape[:2], dtype=bool)
    sidecar = current / (Path(still).stem + ".mask.json")
    if sidecar.is_file():
        x0, y0, x1, y1 = json.loads(sidecar.read_text(encoding="utf-8"))["box"]
        height, width = shape[:2]
        keep[max(0, int(y0 * height)):min(height, int(y1 * height) + 1), max(0, int(x0 * width)):min(width, int(x1 * width) + 1)] = False
    return keep


def compare(current, accepted):
    rows = []
    for still in sorted(accepted.glob("*.jpg")):
        mine = current / still.name
        if not mine.is_file():
            rows.append({"still": still.name, "status": "missing"})
            continue
        a = numpy.asarray(Image.open(still).convert("RGB"), dtype=numpy.int16)
        b = numpy.asarray(Image.open(mine).convert("RGB"), dtype=numpy.int16)
        if a.shape != b.shape:
            rows.append({"still": still.name, "status": "changed", "reason": f"size {a.shape} -> {b.shape}"})
            continue
        keep = mask_of(current, still.name, a.shape)
        diff = numpy.abs(a - b) * keep[:, :, None]
        peak = diff.max(axis=2)
        mean, share = float(diff[keep].mean()), float(100 * (peak[keep] > 48).mean())
        mean_limit, share_limit = limit(still.name)
        changed = mean > mean_limit or share > share_limit
        accepted_marks, mark_reason, mark_rows = marks_of(accepted, still.name), None, []
        if accepted_marks is not None:
            mark_reason, mark_rows = compare_marks(a, b, accepted_marks, marks_of(current, still.name))
            changed = changed or mark_reason is not None
        if changed:
            Image.fromarray(numpy.clip(peak * 4, 0, 255).astype(numpy.uint8)).save(current / (still.stem + "_diff.png"))
        row = {"still": still.name, "status": "changed" if changed else "same", "mean": round(mean, 2),
               "share_over_48": round(share, 3)}
        if mark_reason:
            row["reason"] = mark_reason
        if mark_rows:
            row["marks"] = mark_rows
        if not keep.all():
            row["masked_share"] = round(float(100 * (~keep).mean()), 1)
        rows.append(row)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--current", default=str(ROOT / "Artifacts" / "AimSmoke"))
    parser.add_argument("--accepted", default=str(ROOT / "Artifacts" / "AimSmoke-Accepted"))
    args = parser.parse_args()
    current, accepted = Path(args.current), Path(args.accepted)
    if not accepted.is_dir() or not any(accepted.glob("*.jpg")):
        print("No accepted aim smoke set yet: look at smoke.html, then CaptureAimPreview.ps1 -AcceptSmoke.")
        (current / "compare.json").write_text("[]\n", encoding="utf-8")
        return 0
    rows = compare(current, accepted)
    (current / "compare.json").write_text(json.dumps(rows, indent=2) + "\n", encoding="utf-8")
    for row in rows:
        detail = (f"mean {row['mean']:.2f}, {row['share_over_48']:.2f} % over 48" if "mean" in row else "")
        if row.get("marks"):
            detail += f", {len(row['marks'])} marks"
        if row.get("reason"):
            detail = (detail + "; " if detail else "") + row["reason"]
        print(f"  {row['still']:<28} {row['status']:<8} {detail}")
    bad = [row["still"] for row in rows if row["status"] != "same"]
    if bad:
        print("Changed against the accepted set: " + ", ".join(bad) + ". Look at smoke.html and the _diff.png maps; if the "
              "change is intended, take it with CaptureAimPreview.ps1 -AcceptSmoke.")
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())

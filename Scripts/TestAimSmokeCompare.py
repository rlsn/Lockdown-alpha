import json
import tempfile
import unittest
from pathlib import Path

try:
    import numpy
    from PIL import Image
    import AimSmokeCompare as smoke
except ImportError:  # pragma: no cover - the image libraries are optional on a bare runner
    smoke = None


@unittest.skipUnless(smoke, "numpy and Pillow are needed")
class AimSmokeCompareTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.current = Path(self.temp.name, "current")
        self.accepted = Path(self.temp.name, "accepted")
        self.current.mkdir()
        self.accepted.mkdir()

    def still(self, folder, name, value, patch=None):
        pixels = numpy.full((64, 64, 3), value, dtype=numpy.uint8)
        if patch is not None:
            pixels[:patch, :patch] = 255
        Image.fromarray(pixels).save(folder / name, quality=95)

    def test_noise_passes_a_replaced_icon_fails_and_a_lost_still_is_missing(self):
        self.still(self.accepted, "ground_own_f030.jpg", 100)
        self.still(self.current, "ground_own_f030.jpg", 102)
        self.still(self.accepted, "icons.jpg", 100)
        self.still(self.current, "icons.jpg", 100, patch=20)
        self.still(self.accepted, "self_own_f062.jpg", 100)
        rows = {row["still"]: row["status"] for row in smoke.compare(self.current, self.accepted)}
        self.assertEqual(rows, {"ground_own_f030.jpg": "same", "icons.jpg": "changed", "self_own_f062.jpg": "missing"})
        self.assertTrue((self.current / "icons_diff.png").is_file())

    def test_a_masked_burst_is_left_out_and_a_change_outside_it_still_fails(self):
        self.still(self.accepted, "22_Reaction_Overload.jpg", 100)
        self.still(self.current, "22_Reaction_Overload.jpg", 100, patch=20)
        (self.current / "22_Reaction_Overload.mask.json").write_text('{"box": [0, 0, 0.4, 0.4]}', encoding="utf-8")
        self.still(self.accepted, "ground_own_f030.jpg", 100)
        self.still(self.current, "ground_own_f030.jpg", 100, patch=20)
        (self.current / "ground_own_f030.mask.json").write_text('{"box": [0.5, 0.5, 1, 1]}', encoding="utf-8")
        rows = {row["still"]: row for row in smoke.compare(self.current, self.accepted)}
        self.assertEqual(rows["22_Reaction_Overload.jpg"]["status"], "same")
        self.assertGreater(rows["22_Reaction_Overload.jpg"]["masked_share"], 0)
        self.assertEqual(rows["ground_own_f030.jpg"]["status"], "changed")

    def street(self, mark=None, seed=0, noise=0.0):
        """A 256 x 256 textured plate with one thin ring mark (a tenth of its box) in the colour given, plus JPEG-like noise."""
        rng = numpy.random.default_rng(seed)
        base = numpy.random.default_rng(7).integers(0, 40, (256, 256, 1)) + numpy.array([150, 130, 95])
        pixels = base.astype(numpy.float64)
        if mark is not None:
            y, x = numpy.mgrid[0:256, 0:256]
            ring = numpy.abs(numpy.hypot(x - 64, y - 64) - 12) < 1.2
            pixels[ring] = mark
        pixels += rng.normal(0.0, noise, pixels.shape)
        return pixels

    def pair(self, accepted, current, name="ground_own_f030.jpg", marks=1):
        for folder, pixels in ((self.accepted, accepted), (self.current, current)):
            Image.fromarray(numpy.clip(pixels, 0, 255).astype(numpy.uint8)).save(folder / name, quality=95)
            boxes = [{"kind": 0, "threat": False, "box": [48 / 256, 48 / 256, 80 / 256, 80 / 256]}] * marks
            (folder / (Path(name).stem + ".marks.json")).write_text(json.dumps({"marks": boxes}), encoding="utf-8")
        return smoke.compare(self.current, self.accepted)[0]

    def test_one_mark_swapped_in_hue_or_gone_fails_while_run_noise_passes(self):
        white, red = [255, 244, 228], [255, 40, 25]
        noise = self.pair(self.street(white, seed=1, noise=3.0), self.street(white, seed=2, noise=3.0))
        self.assertEqual(noise["status"], "same", noise)
        swapped = self.pair(self.street(white, seed=1, noise=3.0), self.street(red, seed=2, noise=3.0))
        gone = self.pair(self.street(white, seed=1, noise=3.0), self.street(None, seed=2, noise=3.0))
        for row in (swapped, gone):
            self.assertEqual(row["status"], "changed", row)
            # The whole frame alone would have passed: only the mark's own region catches it.
            self.assertLess(row["mean"], smoke.DEFAULT_LIMIT[0])
            self.assertLess(row["share_over_48"], smoke.DEFAULT_LIMIT[1])
            self.assertTrue(row["reason"].startswith("mark 0"), row)

    def test_a_mark_more_or_fewer_or_no_boxes_written_is_a_change(self):
        white = [255, 244, 228]
        plate = self.street(white, noise=1.0)
        self.assertEqual(self.pair(plate, plate)["status"], "same")
        (self.current / "ground_own_f030.marks.json").write_text(json.dumps({"marks": []}), encoding="utf-8")
        self.assertIn("->", smoke.compare(self.current, self.accepted)[0]["reason"])
        (self.current / "ground_own_f030.marks.json").unlink()
        self.assertEqual(smoke.compare(self.current, self.accepted)[0]["status"], "changed")

    def test_the_fog_still_takes_its_wider_limit(self):
        self.assertGreater(smoke.limit("21_Reaction_Fog_OnKill.jpg")[0], smoke.limit("icons.jpg")[0])
        self.assertEqual(smoke.limit("directional_own_f030.jpg"), smoke.DEFAULT_LIMIT)


if __name__ == "__main__":
    unittest.main()

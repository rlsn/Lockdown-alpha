import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path

from ExportOpponentDecisionSamples import collect, main, parse_sample

SAMPLE = (
    "LogLDAI: Verbose: LD_AI_SAMPLE schema=1 contender=00000000000000000000000000000001 gen=2 life=1 view=17 "
    "t_ms=3000 phase=3 stage=2 level=4 xp=250 hp_p2=5000 max_hp_p2=10000 momentum_p2=2000 "
    "max_momentum_p2=5000 visible_contenders=1 visible_camp_members=3 nearest_contender_cm=1200 "
    "nearest_camp_member_cm=400 warnings=1 grounds=0 marked_camps=1 airdrop=0 leader_level=5 turf=0 "
    "mode=4 reason=12 body=3 build=0 poi=camp_high"
)
TRACED = (
    SAMPLE.replace("schema=1", "schema=2") + " ready=3 source=1 persona=survivor win_bp=2950 hurt_per_s=140 "
    "lasts_ms=1400 bailed=1 errands=255:1.20|3:0.80"
)


class ExportOpponentDecisionSamplesTest(unittest.TestCase):
    def test_parse_sample_types_fields_and_ignores_other_lines(self):
        self.assertIsNone(parse_sample("LogLDAI: Display: ordinary log", 1))
        sample = parse_sample(SAMPLE, 2)
        self.assertEqual(sample["schema"], 1)
        self.assertEqual(sample["xp"], 250)
        self.assertEqual(sample["contender"], "00000000000000000000000000000001")
        self.assertEqual(sample["poi"], "camp_high")

    def test_schema_two_carries_the_decision_trace(self):
        sample = parse_sample(TRACED, 3)
        self.assertEqual(sample["schema"], 2)
        self.assertEqual((sample["persona"], sample["win_bp"], sample["bailed"]), ("survivor", 2950, 1))
        self.assertEqual(sample["errands"], "255:1.20|3:0.80")
        # Schema 1 may carry the ready-skill fields; schema 2 must carry the trace.
        self.assertEqual(parse_sample(SAMPLE + " ready=1 source=0", 4)["ready"], 1)
        with self.assertRaisesRegex(ValueError, "missing sample fields"):
            parse_sample(SAMPLE.replace("schema=1", "schema=2"), 5)
        with self.assertRaisesRegex(ValueError, "unknown sample field 'persona'"):
            parse_sample(SAMPLE + " persona=hunter", 6)

    def test_collect_rejects_bad_schema_and_non_monotonic_progress(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "Telemetry.log"
            log.write_text(SAMPLE + "\n" + SAMPLE.replace("schema=1", "schema=3") + "\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "unsupported decision sample schema"):
                collect(log)
            log.write_text(SAMPLE + "\n" + SAMPLE.replace("t_ms=3000", "t_ms=2000") + "\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "time or cumulative XP regressed"):
                collect(log)

    def test_main_exports_jsonl(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            log, output = root / "Telemetry.log", root / "DecisionSamples.jsonl"
            log.write_text("startup\n" + SAMPLE + "\n", encoding="utf-8")
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(main([str(log), "--output", str(output)]), 0)
            rows = [json.loads(line) for line in output.read_text(encoding="utf-8").splitlines()]
            self.assertEqual(len(rows), 1)
            self.assertEqual(rows[0]["t_ms"], 3000)

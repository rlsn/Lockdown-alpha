"""Tests of empower_stats.py's multi-player sample metrics and momentum source reading (synthetic Host log).

Run: python -B -m unittest discover -s docs/research/gameplay/reconstruction/batch-02/REVIEW -p test_empower_stats.py
"""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import empower_stats as E  # noqa: E402

A, B = "A" * 32, "B" * 32


def heartbeat(t, who, momentum=50):
    return f"LogLDTrace: LD_HEARTBEAT t={t} contender={who} phase=Alive life=1 pos=0,0,0 hp=1/1 momentum={momentum}.00/100.00"


def log_lines():
    lines = [f"LogLDTest: Display: LD_DEV_BOT_BREAKOUT seat=0 contender={A} preset=breakout_minefield status=queued",
             f"LogLDTest: Display: LD_DEV_BOT_BREAKOUT seat=1 contender={B} preset=breakout_hedgehog status=queued"]
    for t in range(1000, 7000, 1000):
        lines += [heartbeat(t, A), heartbeat(t, B)]
        lines.append(f"LogLDCombat: LD_HIT t={t} src={A} src_kind=contender victim={B} victim_kind=contender via=basic "
                     f"controls={'root+slow' if t == 2000 else 'slow' if t == 3000 else '-'}")
    lines += [f"LogLDCombat: LD_AREA_DWELL entity={A} life=1 open=0 dealt_ms=2500 taken_ms=0",
              f"LogLDCombat: LD_AREA_DWELL entity={B} life=1 open=0 dealt_ms=0 taken_ms=2500",
              f"LogLDCombat: LD_MOMENTUM_SRC entity={A} life=1 open=0 entry=50.00 end=60.00 spent=0.00 idle=0.00 blocked=0.00 "
              f"src_basic_pvp=12.00 src_camp_reward=3.00 cd_card_card_next_up=1000",
              f"LogLDMatch: LD_DEATH_RECEIPT contender={B} life=1 t=6500 killer={A} cause=Contender"]
    return lines


class MultiplayerMetricsTest(unittest.TestCase):
    def analyse(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "Telemetry.log"
            path.write_text("\n".join(log_lines()) + "\n", encoding="utf-8")
            return E.analyse(E.read([path]))

    def test_dwell_controls_and_kills_by_sample(self):
        mp = self.analyse()["multiplayer"]
        self.assertEqual(set(mp), {"sample:minefield", "sample:hedgehog"}, "the DEV preset labels the seat")
        mine, hog = mp["sample:minefield"], mp["sample:hedgehog"]
        self.assertEqual((mine["dwell_dealt_s"], hog["dwell_taken_s"]), (2.5, 2.5))
        self.assertEqual((mine["control_hits"], mine["hard_control_hits"]), (2, 1), "root is hard, slow is not")
        self.assertEqual((mine["kills"], hog["deaths"]), (1, 1))
        self.assertGreater(mine["pvp_minutes"], 0)
        self.assertAlmostEqual(mine["control_hits_per_pvp_min"], 2 / mine["pvp_minutes"], places=1)

    def test_momentum_sources_are_named_and_renamed(self):
        sources = self.analyse()["income_by_source"]["sample:minefield"]["sources"]
        self.assertEqual(set(sources), {"basic_pvp", "recovery"}, "camp_reward is the RecoverContender source")


if __name__ == "__main__":
    unittest.main()

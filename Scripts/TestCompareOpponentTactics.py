import random
import tempfile
import unittest
from pathlib import Path

from CompareOpponentTactics import compare, describe, interval


def log(rows, deaths):
    """rows: (contender, slot, off, persona, kills, deaths, winner); deaths: (killer, victim)."""
    lines = [f"LogLDAI: Display: LD_AI_TACTICS contender={c} slot={slot} legacy={1 if off != '0' else 0} off={off} persona={persona}"
             for c, slot, off, persona, _, _, _ in rows]
    lines.append("LogLDMatch: Display: LD_MATCH_HEADER generation=1")
    lines += [f"LogLDMatch: Display: LD_DEATH_RECEIPT contender={victim} life=2 killer={killer} cause=Contender" for killer, victim in deaths]
    lines.append("LogLDMatch: Display: LD_MATCH_SUMMARY_ROW generation=1 contender=H name=p kind=Human left=0 winner=0 level=1 xp=0 kills=0 deaths=4")
    lines += [f"LogLDMatch: Display: LD_MATCH_SUMMARY_ROW generation=1 contender={c} name=a kind=OpponentAI left=0 winner={1 if winner else 0} "
              f"level=16 xp=9000 kills={kills} deaths={died}" for c, _, _, _, kills, died, winner in rows]
    return "\n".join(lines) + "\n"


class CompareOpponentTacticsTests(unittest.TestCase):
    def write(self, folder, name, text):
        path = Path(folder) / name
        path.write_text(text, encoding="utf-8")
        return path

    def test_groups_by_mask_and_counts_kills_between_groups(self):
        with tempfile.TemporaryDirectory() as folder:
            first = self.write(folder, "a.log", log(
                [("A", 0, "0", "hunter", 10, 4, True), ("B", 1, "7fff", "balanced", 3, 9, False)], [("A", "B"), ("A", "B"), ("B", "A"), ("-", "A")]))
            second = self.write(folder, "b.log", log(
                [("C", 0, "7fff", "balanced", 5, 7, False), ("D", 1, "0", "survivor", 8, 2, True)], [("D", "C")]))
            report = compare([first, second])
        self.assertEqual(report["matches"], 2)
        self.assertEqual(report["groups"]["0"]["kills"]["n"], 2)
        self.assertEqual(report["groups"]["0"]["kills"]["mean"], 9)
        self.assertEqual(report["groups"]["7fff"]["deaths"]["mean"], 8)
        self.assertEqual(report["groups"]["0"]["kd_diff"]["mean"], 6)
        self.assertEqual(report["wins"], {"0": 2, "7fff": 0})
        self.assertEqual(report["kills_between"], {"0>7fff": 3, "7fff>0": 1})
        self.assertIn("kills killer>victim: 0>7fff 3, 7fff>0 1", describe(report))

    def test_groups_by_persona(self):
        with tempfile.TemporaryDirectory() as folder:
            path = self.write(folder, "a.log", log(
                [("A", 0, "0", "hunter", 10, 4, True), ("B", 1, "0", "survivor", 3, 1, False)], []))
            report = compare([path], by="persona")
        self.assertEqual(sorted(report["groups"]), ["hunter", "survivor"])
        self.assertEqual(report["groups"]["survivor"]["deaths"]["mean"], 1)

    def test_a_match_without_summary_rows_is_left_out(self):
        with tempfile.TemporaryDirectory() as folder:
            text = log([("A", 0, "0", "hunter", 1, 1, False)], []) + "LogLDMatch: Display: LD_MATCH_HEADER generation=2\n"
            report = compare([self.write(folder, "a.log", text)])
        self.assertEqual(report["matches"], 1)

    def test_interval_brackets_the_mean_and_is_reproducible(self):
        values = [1, 2, 3, 4, 10]
        first = interval(values, random.Random(3))
        again = interval(values, random.Random(3))
        self.assertEqual(first, again)
        self.assertLessEqual(first["low"], first["mean"])
        self.assertGreaterEqual(first["high"], first["mean"])
        self.assertEqual(interval([4], random.Random(1)), {"n": 1, "mean": 4, "low": 4, "high": 4})
        self.assertIsNone(interval([], random.Random(1)))


if __name__ == "__main__":
    unittest.main()

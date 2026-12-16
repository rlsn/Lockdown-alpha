import copy
import subprocess
import tempfile
import unittest
from pathlib import Path

import CheckOfflineContracts as gate


def value(number):
    return {"unit": "x", "value": number}


CONTENT = {
    "parameters": {
        "CAMP.ActivePerSegment": 32, "CAMP.ActiveQuadrantLower": 2, "CAMP.UpperOpenSegment": 2,
        "CAMP.EliteOpenSegment": 3, "CAMP.AncientOpenSegment": 3, "CAMP.GrowthStagesPerSegment": 3,
        "CAMP.GrowthMaxStage": 10, "CAMP.GrowthRewardXPRatioPerStage": value(0.12), "AI.XPBonus": value(0.22),
        "OBJECTIVE.ArenaMinOpenSec": value(12), "OBJECTIVE.ArenaFloorDamage": value(180), "OBJECTIVE.EscortSec": value(55),
        "COMBAT.CommitDisplaceCm": value(320), "SKILL.AceWallStunSec": value(0.65),
    },
    "progression": {"xp_thresholds": [0] * 15 + [9000]},
    "camps": {
        "monsters": [
            {"id": "low", "tier": "Low", "count_per_camp": 3, "reward_xp": 24},
            {"id": "mid", "tier": "Mid", "count_per_camp": 2, "reward_xp": 84},
            {"id": "elite", "tier": "Elite", "count_per_camp": 1, "reward_xp": 440},
        ],
        "placements": [{"anchor_id": "l01", "monster_id": "low"}, {"anchor_id": "m01", "monster_id": "mid"},
                       {"anchor_id": "e01", "monster_id": "elite"}],
    },
}
WORLD = {"anchors": [{"id": i, "kind": k} for i, k in (
    ("capture", "Capture"), ("final_delivery_0", "FinalDelivery"), ("locker_0", "Locker"), ("locker_1", "Locker"),
    ("l01", "Camp"), ("m01", "Camp"), ("e01", "Camp"))]}
SOURCES = {"area": "FMath::Sqrt(1.+Delta)", "heavy": "Out.CommitDisplaceCm = CastCm(Parameters.Grammar.CommitDisplaceCm);"}


class OfflineContractTests(unittest.TestCase):
    def test_approved_ledger_passes(self):
        self.assertEqual(gate.check_economy(CONTENT, WORLD), [])
        self.assertEqual(gate.check_objectives(CONTENT, WORLD), [])
        self.assertEqual(gate.check_grammar(CONTENT, SOURCES), [])

    def test_camp_pool_opens_elite_only_in_f3(self):
        # F1 and F2 stand the elite camp in at the mid camp (168); F3 pays 440. Each segment grows by its last stage.
        expected = (24 * 3 + 168 + 168) * (1 + 0.12 * 2) + (72 + 168 + 168) * (1 + 0.12 * 5) + (72 + 168 + 440) * (1 + 0.12 * 8)
        self.assertEqual(gate.camp_pool_xp(CONTENT, WORLD), round(expected))

    def test_economy_regressions_fail(self):
        for key, bad in (("CAMP.ActivePerSegment", 64), ("CAMP.ActiveQuadrantLower", 1), ("CAMP.EliteOpenSegment", 2),
                         ("AI.XPBonus", value(0.38))):
            with self.subTest(key=key):
                content = copy.deepcopy(CONTENT)
                content["parameters"][key] = bad
                self.assertTrue(gate.check_economy(content, WORLD))
        content = copy.deepcopy(CONTENT)
        content["progression"]["xp_thresholds"][15] = 7365
        self.assertTrue(gate.check_economy(content, WORLD))
        content = copy.deepcopy(CONTENT)
        content["camps"]["monsters"][2]["reward_xp"] = 100000
        self.assertTrue(any("pool" in e for e in gate.check_economy(content, WORLD)))

    def test_objective_regressions_fail(self):
        for key, bad in (("OBJECTIVE.ArenaMinOpenSec", value(4)), ("OBJECTIVE.ArenaFloorDamage", value(1)),
                         ("OBJECTIVE.EscortSec", value(45))):
            with self.subTest(key=key):
                content = copy.deepcopy(CONTENT)
                content["parameters"][key] = bad
                self.assertTrue(gate.check_objectives(content, WORLD))
        world = {"anchors": [a for a in WORLD["anchors"] if not a["id"].startswith("final_delivery_")]}
        self.assertTrue(gate.check_objectives(CONTENT, world))

    def test_grammar_regressions_fail(self):
        content = copy.deepcopy(CONTENT)
        content["parameters"]["COMBAT.CommitDisplaceCm"] = value(150)
        content["parameters"]["SKILL.AceWallStunSec"] = value(0.5)
        self.assertEqual(len(gate.check_grammar(content, SOURCES)), 2)
        linear = {"area": "Radius * (1. + AreaBp / 10000.)", "heavy": "ThreatDisplaceCm"}
        self.assertEqual(len(gate.check_grammar(CONTENT, linear)), 2)

    def test_removed_tests_counts_net_deletions(self):
        diff = "\n".join([
            "--- a/Source/LockdownTests/Private/X.cpp", "+++ b/Source/LockdownTests/Private/X.cpp",
            '-IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGone, "Lockdown.Rules.Gone", Flags)',
            '-        && Trial(TEXT("Precast W juggle"), {Heavy, Juggle}, 0., false, true)',
            '-IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoved, "Lockdown.Rules.Moved", Flags)',
            '+IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoved, "Lockdown.Rules.Moved", Flags)',
            "-    def test_old_case(self):",
        ])
        self.assertEqual(gate.removed_tests(diff), {"Lockdown.Rules.Gone", "Precast W juggle", "test_old_case"})

    def test_deleted_test_fails_against_base_unless_registered(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            test = root / "Source" / "LockdownTests" / "Private" / "X.cpp"
            test.parent.mkdir(parents=True)
            test.write_text('IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKeep, "Lockdown.Rules.Keep", Flags)\n', encoding="utf-8")
            git = ["git", "-C", temp, "-c", "user.email=t@t", "-c", "user.name=t"]
            subprocess.run([*git, "init", "-q"], check=True)
            subprocess.run([*git, "add", "-A"], check=True)
            subprocess.run([*git, "commit", "-q", "-m", "base"], check=True)
            self.assertEqual(gate.check_removed_tests(root, "HEAD"), [])
            test.write_text("", encoding="utf-8")
            errors = gate.check_removed_tests(root, "HEAD")
            self.assertEqual(len(errors), 1)
            self.assertIn("Lockdown.Rules.Keep", errors[0])
            gate.ALLOWED_REMOVED_TESTS["Lockdown.Rules.Keep"] = "replaced by a table-driven test"
            try:
                self.assertEqual(gate.check_removed_tests(root, "HEAD"), [])
            finally:
                del gate.ALLOWED_REMOVED_TESTS["Lockdown.Rules.Keep"]
            self.assertEqual(gate.check_removed_tests(root, "no-such-base"), [])

    def test_runtime_label_loads_fail(self):
        loads = {
            "Source/Lockdown/Private/A.cpp": 'const UPrimaryAssetLabel* Label = LoadObject<UPrimaryAssetLabel>(nullptr, Path);',
            "Source/Lockdown/Private/B.cpp": "static const TSoftObjectPtr<UPrimaryAssetLabel> Binding(Path);",
            "Source/Lockdown/Private/C.cpp": '#include "Engine/PrimaryAssetLabel.h"',
        }
        self.assertEqual(len(gate.check_runtime_labels(loads)), 3)
        named = {"Source/Lockdown/Public/D.h": "// UPrimaryAssetLabel::UpdateAssetBundleData re-registers rules (PrimaryAssetLabel:x)",
                 "Source/Lockdown/Private/E.cpp": 'RuntimeLabelLayers(TEXT("特效_玩家阵亡"), Layers);'}
        self.assertEqual(gate.check_runtime_labels(named), [])
        self.assertFalse(any(path.startswith(gate.RUNTIME_LABEL_EXEMPT) for path in gate.runtime_sources(gate.ROOT)))

    def test_repository_contracts_pass_fast(self):
        self.assertEqual(gate.run(gate.ROOT, "origin/main", skip_git=True), [])


if __name__ == "__main__":
    unittest.main()

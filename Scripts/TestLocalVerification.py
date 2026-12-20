import contextlib
import io
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import CheckRuleReport as rules
import CIChangeScope
import LocalVerification as verify


class LocalVerificationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def write(self, name, text=""):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        return path

    def test_python_transitive_imports_data_and_unrelated_test(self):
        self.write("Scripts/Reader.py", 'from pathlib import Path\nDATA = Path("SourceData", "Demo")\n')
        self.write("Scripts/Wrapper.py", "import Reader\n")
        self.write("Scripts/TestReader.py", "import Wrapper\n")
        self.write("Scripts/TestOther.py", "import unittest\n")
        graph = verify.Dependencies(self.root)
        for change in ("Scripts/Reader.py", "SourceData/Demo/content.json"):
            self.assertEqual(graph.python_tests([change]), {"TestReader.py": [change]})
        self.assertEqual(graph.python_tests(["SourceData/Audio/cues.json"]), {})

    def test_deleted_module_and_dynamic_script_reference(self):
        self.write("Scripts/TestGone.py", 'import Gone\n')
        self.write("Scripts/TestTool.py", 'COMMAND = "Tool.py"\n')
        graph = verify.Dependencies(self.root)
        self.assertIn("TestGone.py", graph.python_tests(["Scripts/Gone.py"]))
        self.assertIn("TestTool.py", graph.python_tests(["Scripts/Tool.py"]))

    def test_shared_import_analysis_retains_relative_deleted_edges_and_cycles(self):
        self.write("Scripts/TestImports.py", 'import Wrapper as alias\nfrom Wrapper.tools import item\n')
        self.write("Scripts/Wrapper.py", 'import TestImports\nfrom .Gone import item\nimport json\n')
        graph = verify.Dependencies(self.root)
        self.assertIn("TestImports.py", graph.python_tests(["Scripts/Gone.py"]))
        self.assertNotIn("Scripts/json.py", graph.python["Scripts/Wrapper.py"])

    def test_reverse_include_links_implementation_and_cycles(self):
        self.write("Source/Game/Public/Combat.h", '#include "Types.h"\n')
        self.write("Source/Game/Public/Types.h", '#include "Combat.h"\n')
        self.write("Source/Game/Private/Combat.cpp", '#include "Combat.h"\n#include "PrivateOnly.h"\n')
        self.write("Source/Game/Private/PrivateOnly.h")
        self.write("Source/Tests/Private/CombatTests.cpp",
                   '#include "Combat.h"\nIMPLEMENT_SIMPLE_AUTOMATION_TEST(FTest, "Lockdown.Rules.Combat.Damage", Flags)\n')
        self.write("Source/Tests/Private/OtherTests.cpp",
                   '#include "PrivateOnly.h"\nIMPLEMENT_SIMPLE_AUTOMATION_TEST(FOther, "Lockdown.Rules.Other", Flags)\n')
        graph = verify.Dependencies(self.root)
        self.assertEqual(graph.rule_tests(["Source/Game/Private/Combat.cpp"]),
                         {"Lockdown.Rules.Combat.Damage": ["Source/Game/Private/Combat.cpp"]})
        self.assertIn("Lockdown.Rules.Combat.Damage", graph.rule_tests(["Source/Game/Public/Types.h"]))

    def test_broad_selection_defers_instead_of_running_all(self):
        self.write("Scripts/Common.py")
        for n in range(14):
            self.write(f"Scripts/Test{n}.py", "import Common\n")
        plan = verify.make_plan(self.root, ["Scripts/Common.py"], rules="Auto")
        self.assertFalse(any(step["kind"] == "python" for step in plan["steps"]))
        self.assertTrue(any("CI" in reason for reason in plan["deferred"]))
        plan = verify.make_plan(self.root, [], filters=["Lockdown.Rules"])
        self.assertFalse(any(step["kind"] == "rules" for step in plan["steps"]))
        self.assertTrue(any("CI" in reason for reason in plan["deferred"]))

    def test_selected_import_rule_is_not_silently_skipped(self):
        plan = verify.make_plan(self.root, [], filters=["Lockdown.Rules.DemoContent.TypedProjection"])
        command = plan["steps"][0]["command"]
        self.assertEqual(command[command.index("-ImportTests") + 1], "Run")
        self.assertIn("Lockdown.Rules.DemoContent.TypedProjection", command[-1])

    def test_unknown_module_reports_gap_without_full_fallback(self):
        self.write("Scripts/Unknown.py")
        plan = verify.make_plan(self.root, ["Scripts/Unknown.py"])
        self.assertEqual([step["id"] for step in plan["steps"]], ["docs"])
        self.assertTrue(any("No statically reachable" in reason for reason in plan["deferred"]))

    def test_doc_and_workflow_changes_run_doc_check(self):
        plan = verify.make_plan(self.root, ["docs/DEVELOPMENT.md", "AGENTS.md"])
        self.assertEqual([step["id"] for step in plan["steps"]], ["docs"])
        self.assertEqual(plan["steps"][0]["command"][-1], "Scripts/CheckDocs.py")
        workflow = verify.make_plan(self.root, [".github/workflows/pr-check.yml"])
        self.assertEqual([step["id"] for step in workflow["steps"]], ["docs"])
        self.write("Scripts/TestHooksCfg.py", 'from pathlib import Path\nCFG = ROOT / ".claude" / "settings.json"\n')
        claude_plan = verify.make_plan(self.root, [".claude/settings.json"])
        self.assertEqual([step["id"] for step in claude_plan["steps"]], ["docs", "TestHooksCfg.py"])
        self.assertEqual(claude_plan["deferred"], [])
        mixed = verify.make_plan(self.root, ["README.md", "Source/Game/Private/Combat.cpp"])
        self.assertEqual([step["id"] for step in mixed["steps"]], ["docs", "CheckOfflineContracts", "editor"])

    def test_offline_contracts_run_for_data_and_native_changes_only(self):
        for change in ("Source/Game/Private/Combat.cpp", "SourceData/Demo/content.json"):
            with self.subTest(change=change):
                plan = verify.make_plan(self.root, [change], base="main")
                step = next(step for step in plan["steps"] if step["id"] == "CheckOfflineContracts")
                self.assertEqual(step["command"][-3:], ["Scripts/CheckOfflineContracts.py", "--base", "main"])
                self.assertIs(step["cacheable"], False)
        docs = verify.make_plan(self.root, ["docs/DEVELOPMENT.md"])
        self.assertNotIn("CheckOfflineContracts", [step["id"] for step in docs["steps"]])

    def test_shader_only_change_compiles_regenerates_and_smokes_without_a_build(self):
        self.write(verify.AIM_SHADER, "return 0;\n")
        plan = verify.make_plan(self.root, [verify.AIM_SHADER])
        self.assertEqual([step["id"] for step in plan["steps"]], ["docs", "aim-shader", "aim-material", "aim-smoke"])
        self.assertEqual(plan["steps"][2]["outputs"], [verify.AIM_MATERIAL])
        self.assertNotIn("No automatic local check", " ".join(plan["deferred"]))
        # A material newer than its sources is not regenerated; a HUD source still smokes after the build.
        self.write(verify.AIM_MATERIAL, "asset")
        fresh = verify.make_plan(self.root, [verify.AIM_SHADER])
        self.assertNotIn("aim-material", [step["id"] for step in fresh["steps"]])
        hud = verify.make_plan(self.root, ["Source/Lockdown/Private/UI/LDHUD.cpp"])
        ids = [step["id"] for step in hud["steps"]]
        self.assertLess(ids.index("editor"), ids.index("aim-smoke"))
        other = verify.make_plan(self.root, ["Source/Lockdown/Private/AI/LDOpponentPolicy.cpp"])
        self.assertNotIn("aim-smoke", [step["id"] for step in other["steps"]])

    def test_ui_root_change_runs_the_fault_bumper_page_after_the_build(self):
        plan = verify.make_plan(self.root, ["Source/Lockdown/Private/UI/LDUIRoot.cpp"])
        ids = [step["id"] for step in plan["steps"]]
        self.assertLess(ids.index("editor"), ids.index("fault-bumper"))
        step = plan["steps"][ids.index("fault-bumper")]
        self.assertEqual(step["command"][-3:], ["Scripts/CaptureUICoverage.ps1", "-Pages", "Match_Fault"])
        self.assertIn("Binaries", step["inputs"])
        self.assertNotIn("aim-smoke", ids)
        script = verify.make_plan(self.root, ["Scripts/CaptureUICoverage.ps1"])
        self.assertIn("fault-bumper", [s["id"] for s in script["steps"]])
        self.assertNotIn("No automatic local check", " ".join(script["deferred"]))
        hud = verify.make_plan(self.root, ["Source/Lockdown/Private/UI/LDHUD.cpp"])
        self.assertNotIn("fault-bumper", [s["id"] for s in hud["steps"]])

    def test_executed_steps_are_marked_orchestrated(self):
        seen = {}

        class Process:
            stdout = iter(())

            def __init__(self, *args, **kwargs):
                seen.update(kwargs.get("env") or {})

            def __enter__(self):
                return self

            def __exit__(self, *args):
                return False

            def wait(self):
                return 0

            def poll(self):
                return 0

        with mock.patch.object(verify.subprocess, "Popen", Process):
            verify.execute(self.root, ["tool"], self.root / "log.txt")
        self.assertEqual(seen.get("LD_VERIFICATION_ORCHESTRATED"), "1")

    def test_agent_rule_formats_use_the_documentation_gate(self):
        for path in (".claude/rules/domain.md", ".cursor/rules/domain.mdc", ".cursorrules",
                     ".github/skills/example/SKILL.md"):
            with self.subTest(path=path):
                plan = verify.make_plan(self.root, [path])
                self.assertEqual([step["id"] for step in plan["steps"]], ["docs"])
                self.assertIn(path, plan["steps"][0]["inputs"])
                self.assertEqual(plan["deferred"], [])

    def test_source_and_workflow_changes_run_uncached_documentation_checks(self):
        for path in ("Source/Game/Private/Combat.cpp", ".github/workflows/pr-check.yml"):
            with self.subTest(path=path):
                plan = verify.make_plan(self.root, [path])
                step, = [item for item in plan["steps"] if item["id"] == "docs"]
                self.assertFalse(step["cacheable"])

    def test_documentation_check_reruns_when_unchanged_link_target_changes(self):
        checker = Path(__file__).with_name("CheckDocs.py")
        self.write("Scripts/CheckDocs.py", checker.read_text(encoding="utf-8"))
        target = self.write("Source/Example.cpp", "one\ntwo\n")
        self.write("README.md", "[source](Source/Example.cpp#L2)\n")
        step, = verify.make_plan(self.root, ["README.md"])["steps"]
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            verify.run_step(self.root, step)
            target.write_text("one\n", encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "Check failed"):
                verify.run_step(self.root, step)
        self.assertIn("invalid source line anchor", output.getvalue())

    def test_asset_manifest_changes_select_an_uncached_local_check(self):
        changes = ("Scripts/ThirdPartyAssets.py", "SourceData/ThirdParty/third_party_assets.json",
                   "SourceData/Art/art_assets.json", "SourceData/Audio/audio_cues.json",
                   "Content/ThirdParty/Fab/Pack/Asset.uasset", ".gitignore", ".gitattributes")
        for path in changes:
            with self.subTest(path=path):
                plan = verify.make_plan(self.root, [path])
                step, = [item for item in plan["steps"] if item["id"] == "third-party"]
                self.assertEqual(step["command"][-2:], ["Scripts/ThirdPartyAssets.py", "check"])
                self.assertFalse(step["cacheable"])
                self.assertIn(path, step["reason"])
        self.assertNotIn("third-party", [item["id"] for item in
                                         verify.make_plan(self.root, ["docs/DEVELOPMENT.md"])["steps"]])

    def test_unicode_git_paths_select_asset_check_in_worktree_and_commits(self):
        def git(*args):
            subprocess.run(["git", "-C", str(self.root), *args], check=True, capture_output=True)

        git("init", "-q")
        git("config", "user.email", "t@example.com")
        git("config", "user.name", "t")
        git("config", "core.quotePath", "true")
        self.write("README.md", "base")
        git("add", "-A")
        git("commit", "-q", "-m", "base")
        staged = "Content/ThirdParty/Fab/测试/已暂存.uasset"
        untracked = "Content/ThirdParty/Fab/测试/未跟踪.uasset"
        self.write(staged, "staged")
        git("add", "-A")
        self.write(untracked, "untracked")
        with mock.patch.object(CIChangeScope, "ROOT", self.root):
            paths, deleted = CIChangeScope.changed_paths("HEAD", None)
            self.assertEqual((paths, deleted), (sorted([staged, untracked]), set()))
            step, = [item for item in verify.make_plan(self.root, paths)["steps"] if item["id"] == "third-party"]
            self.assertEqual(step["reason"], sorted([staged, untracked]))
            git("add", "-A")
            git("commit", "-q", "-m", "head")
            self.assertEqual(CIChangeScope.changed_paths("HEAD~1", "HEAD"), (sorted([staged, untracked]), set()))

    def test_fixture_suites_do_not_fingerprint_installed_fab_assets(self):
        graph = verify.Dependencies(verify.ROOT)
        with mock.patch.object(verify, "Dependencies", return_value=graph):
            steps = {}
            for change in ("Scripts/CheckDocs.py", "Scripts/ThirdPartyAssets.py"):
                plan = verify.make_plan(self.root, [change])
                steps.update({step["id"]: step for step in plan["steps"] if step["kind"] == "python"})
        suites = ("TestCheckDocs.py", "TestThirdPartyAssets.py", "TestLocalVerification.py")
        asset = self.write("Content/ThirdParty/Fab/Pack/Asset.uasset", "first")
        credits = self.write("Content/ThirdParty/CREDITS.md", "first")
        scandir = verify.os.scandir

        def scan(path):
            if Path(path) == asset.parent.parent:
                raise AssertionError("must not enumerate installed Fab assets")
            return scandir(path)

        with mock.patch.object(verify.os, "scandir", side_effect=scan):
            before = {name: verify.cache_key(self.root, steps[name]) for name in suites}
            asset.write_text("changed", encoding="utf-8")
            self.assertEqual(before, {name: verify.cache_key(self.root, steps[name]) for name in suites})
            credits.write_text("changed", encoding="utf-8")
            self.assertNotEqual(before["TestCheckDocs.py"], verify.cache_key(self.root, steps["TestCheckDocs.py"]))

        self.write("Scripts/TestReader.py", 'DATA = "Content/ThirdParty/Fab"\n')
        reader, = [step for step in verify.make_plan(self.root, ["Scripts/TestReader.py"])["steps"]
                   if step["id"] == "TestReader.py"]
        first = verify.cache_key(self.root, reader)
        asset.write_text("changed again", encoding="utf-8")
        self.assertNotEqual(first, verify.cache_key(self.root, reader))

    def test_asset_check_runs_again_without_a_cached_git_index_result(self):
        plan = verify.make_plan(self.root, ["SourceData/ThirdParty/third_party_assets.json"])
        step, = [item for item in plan["steps"] if item["id"] == "third-party"]
        calls = []

        def execute(root, command, log):
            calls.append(command)
            log.write_text("passed\n", encoding="utf-8")

        with mock.patch.object(verify, "execute", side_effect=execute):
            verify.run_step(self.root, step)
            self.assertIsNone(verify.cached_result(self.root, step))
            verify.run_step(self.root, step)
        self.assertEqual(len(calls), 2)
        self.assertFalse(verify.record_path(self.root, step).exists())

    def test_execute_closes_the_child_output_pipe_on_success_and_failure(self):
        spawn = subprocess.Popen
        for exit_code in (0, 1):
            with self.subTest(exit_code=exit_code):
                children = []

                def start(*args, **kwargs):
                    child = spawn(*args, **kwargs)
                    children.append(child)
                    return child

                command = [sys.executable, "-c", f"print('result'); raise SystemExit({exit_code})"]
                with mock.patch.object(verify.subprocess, "Popen", side_effect=start):
                    if exit_code:
                        with self.assertRaisesRegex(RuntimeError, "Check failed"):
                            verify.execute(self.root, command, self.root / "check.log")
                    else:
                        verify.execute(self.root, command, self.root / "check.log")
                self.assertEqual(len(children), 1)
                self.assertTrue(children[0].stdout.closed)

    def test_fingerprint_covers_membership_and_missing_inputs(self):
        path = self.write("SourceData/Demo/a.json", "one")
        first = verify.fingerprint(self.root, ["SourceData"])
        self.assertEqual(first, verify.fingerprint(self.root, ["SourceData"]))
        self.write("SourceData/Demo/b.json", "two")
        self.assertNotEqual(first, verify.fingerprint(self.root, ["SourceData"]))
        (self.root / "SourceData/Demo/b.json").unlink()
        self.assertEqual(first, verify.fingerprint(self.root, ["SourceData"]))
        path.unlink()
        self.assertNotEqual(first, verify.fingerprint(self.root, ["SourceData"]))

    def test_hook_cache_ignores_nested_checkouts_but_not_settings(self):
        self.write("Scripts/TestHooks.py", 'import Hooks\nCFG = ROOT / ".claude" / "settings.json"\n')
        self.write("Scripts/Hooks.py", 'def legacy(root): return root / ".claude" / "worktrees"\n')
        cfg = self.write(".claude/settings.json", "{}")
        step, = [item for item in verify.make_plan(self.root, [".claude/settings.json"])["steps"]
                 if item["id"] == "TestHooks.py"]
        first = verify.cache_key(self.root, step)
        self.write(".claude/worktrees/other/Binaries/editor.dll", "unrelated")
        self.assertEqual(first, verify.cache_key(self.root, step))
        cfg.write_text('{"hooks":{}}', encoding="utf-8")
        self.assertNotEqual(first, verify.cache_key(self.root, step))

    def test_local_engine_binding_invalidates_native_check_cache(self):
        plan = verify.make_plan(self.root, ["Source/Game/Private/Combat.cpp"],
                                filters=["Lockdown.Rules.DemoMatchIdentity"])
        for step in (item for item in plan["steps"] if item["kind"] in ("build", "rules")):
            with self.subTest(step=step["id"]):
                first = verify.cache_key(self.root, step)
                self.write(".env", 'LD_UE_ROOT="C:\\Engine One"\n')
                second = verify.cache_key(self.root, step)
                self.assertNotEqual(first, second)
                self.write(".env", 'LD_UE_ROOT="C:\\Engine Two"\n')
                self.assertNotEqual(second, verify.cache_key(self.root, step))
                (self.root / ".env").unlink()

    def test_asset_edit_keeps_build_record_but_not_rule_record(self):
        plan = verify.make_plan(self.root, ["Source/Game/Private/Combat.cpp"],
                                filters=["Lockdown.Rules.DemoMatchIdentity"])
        steps = {step["id"]: step for step in plan["steps"]}
        build, rules = (verify.cache_key(self.root, steps[name]) for name in ("editor", "rules"))
        self.write("Content/ThirdParty/Fab/Pack/Asset.uasset", "asset")
        self.assertEqual(build, verify.cache_key(self.root, steps["editor"]))
        self.assertNotEqual(rules, verify.cache_key(self.root, steps["rules"]))
        self.write("Content/Lockdown/Art/Wall.uasset", "asset")
        self.write("SourceData/Demo/content.json", "{}")
        self.assertEqual(build, verify.cache_key(self.root, steps["editor"]))
        self.assertNotEqual(rules, verify.cache_key(self.root, steps["rules"]))
        self.write("Content/Lockdown/Data/Demo/world.json", "{}")
        self.assertNotEqual(build, verify.cache_key(self.root, steps["editor"]))

    def test_cache_requires_evidence_outputs_and_identical_inputs(self):
        self.write("input.txt", "a")
        output = self.write("Binaries/tool.dll", "binary")
        step = {"id": "test", "kind": "test", "reason": [], "inputs": ["input.txt"],
                "outputs": ["Binaries"], "command": [sys.executable, "-c", "print('passed')"]}
        with mock.patch.object(verify, "environment_identity", return_value={"python": "fixture"}):
            result = verify.run_step(self.root, step)
            self.assertTrue(verify.cached_result(self.root, step))
            self.assertEqual(verify.run_step(self.root, step)["log"], result["log"])
            self.write("unrelated.txt", "unrelated")
            self.assertTrue(verify.cached_result(self.root, step))
            self.write("input.txt", "changed")
            self.assertIsNone(verify.cached_result(self.root, step))
            self.write("input.txt", "a")
            self.assertTrue(verify.cached_result(self.root, step))
            output.unlink()
            self.assertIsNone(verify.cached_result(self.root, step))
            output.write_text("binary", encoding="utf-8")
            (self.root / result["log"]).unlink()
            self.assertIsNone(verify.cached_result(self.root, step))

    def test_mid_run_input_change_is_not_cached(self):
            self.write("input.txt", "a")
            step = {"id": "test", "kind": "test", "reason": [], "inputs": ["input.txt"], "outputs": [],
                    "command": [sys.executable, "-c", "from pathlib import Path; Path('input.txt').write_text('b')"]}
            with self.assertRaisesRegex(RuntimeError, "Inputs changed"):
                verify.run_step(self.root, step)
            self.assertIsNone(verify.cached_result(self.root, step))

    @unittest.skipUnless(shutil.which("pwsh"), "PowerShell 7 required")
    def test_full_ci_mode_reaches_engine_with_unchanged_gate_options(self):
            runner = Path(__file__).with_name("RunTests.ps1")
            self.write("Scripts/RunTests.ps1", runner.read_text(encoding="utf-8"))
            self.write("Scripts/Common.ps1",
                       'function python { $global:LASTEXITCODE=0; \'{"partial":false}\' }\n'
                       'function Resolve-LDEngine { throw "EXPLICIT_ENGINE_REACHED" }\n')
            for mode in ("Run", "Skip"):
                done = subprocess.run(["pwsh", "-NoProfile", "-File", str(self.root / "Scripts/RunTests.ps1"),
                                       "-Full", "-ImportTests", mode],
                                      capture_output=True, text=True, encoding="utf-8", timeout=30)
                self.assertNotEqual(done.returncode, 0)
                self.assertIn("EXPLICIT_ENGINE_REACHED", done.stderr)

    def test_force_failure_invalidates_prior_success(self):
        self.write("input.txt", "a")
        step = {"id": "test", "kind": "test", "reason": [], "inputs": ["input.txt"], "outputs": [],
                "command": [sys.executable, "-c", "print('passed')"]}
        verify.run_step(self.root, step)
        self.assertTrue(verify.cached_result(self.root, step))
        with mock.patch.object(verify, "execute", side_effect=RuntimeError("failed")):
            with self.assertRaisesRegex(RuntimeError, "failed"):
                verify.run_step(self.root, step, force=True)
        self.assertIsNone(verify.cached_result(self.root, step))

    def run_native_to_engine_boundary(self, *args):
        source = Path(__file__).parent
        self.write("Scripts/RunTests.ps1", (source / "RunTests.ps1").read_text(encoding="utf-8"))
        self.write("Scripts/CheckRuleReport.py",
                   f"import runpy\nrunpy.run_path({str(source / 'CheckRuleReport.py')!r}, run_name='__main__')\n")
        self.write("Scripts/Common.ps1", 'function Resolve-LDEngine { throw "TEST_ENGINE_BOUNDARY_REACHED" }\n')
        return subprocess.run(["pwsh", "-NoProfile", "-File", str(self.root / "Scripts/RunTests.ps1"), *args],
                              capture_output=True, text=True, encoding="utf-8", timeout=30)

    @unittest.skipUnless(shutil.which("pwsh"), "PowerShell 7 required")
    def test_combined_prefixes_cannot_select_complete_run_or_skip_gate(self):
        prefixes = sorted({".".join(name.split(".")[:3]) for name in rules.REQUIRED_TESTS})
        for mode in ("Run", "Skip"):
            with self.subTest(mode=mode):
                selected = rules.select_tests(prefixes, skip_import=mode == "Skip")
                self.assertEqual(selected, rules.REQUIRED_TESTS - (rules.IMPORT_TESTS if mode == "Skip" else set()))
                done = self.run_native_to_engine_boundary("-Filter", ",".join(prefixes), "-ImportTests", mode)
                self.assertNotEqual(done.returncode, 0)
                self.assertIn("choose explicit -Full", done.stderr)
                self.assertNotIn("TEST_ENGINE_BOUNDARY_REACHED", done.stderr)

    @unittest.skipUnless(shutil.which("pwsh"), "PowerShell 7 required")
    def test_specific_partial_prefix_still_reaches_engine_boundary(self):
        for mode in ("Run", "Skip"):
            with self.subTest(mode=mode):
                done = self.run_native_to_engine_boundary("-Filter", "Lockdown.Rules.DemoMatchIdentity",
                                                         "-ImportTests", mode)
                self.assertNotEqual(done.returncode, 0)
                self.assertIn("TEST_ENGINE_BOUNDARY_REACHED", done.stderr)

    @unittest.skipUnless(shutil.which("pwsh"), "PowerShell 7 required")
    def test_unfiltered_native_refuses_before_loading_engine(self):
        runner = Path(__file__).with_name("RunTests.ps1")
        for args in ([], ["-ImportTests", "Run"], ["-Filter", "Lockdown.Rules"],
                     ["-Full", "-Filter", "Lockdown.Rules.DemoGrowth"]):
            done = subprocess.run(["pwsh", "-NoProfile", "-File", str(runner), *args],
                                  capture_output=True, text=True, encoding="utf-8", timeout=30)
            self.assertNotEqual(done.returncode, 0)
            self.assertIn("explicit", done.stderr.lower())
            self.assertNotIn("Resolve-LDEngine", done.stderr)


if __name__ == "__main__":
    unittest.main()

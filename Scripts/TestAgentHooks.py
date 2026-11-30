import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import AgentHooks

ROOT = Path(__file__).resolve().parents[1]
CLAUDE_SETTINGS = ROOT / ".claude" / "settings.json"


def git(cwd: Path, *args: str) -> subprocess.CompletedProcess:
    return subprocess.run(
        ["git", "--no-pager", "-C", str(cwd), *args],
        check=True,
        capture_output=True,
        text=True,
        encoding="utf-8",
    )


class PreToolUseTests(unittest.TestCase):
    def test_blocks_force_push_variants_and_allows_normal_push(self):
        for cmd in (
            "git push --force origin feature",
            "git push --force-with-lease origin feature",
            "git -C . push -f origin feature",
            "git status && git push origin +HEAD:main",
        ):
            with self.subTest(cmd=cmd):
                res = AgentHooks.evaluate_pre_tool_use(
                    {"tool_name": "Bash", "cwd": str(ROOT), "tool_input": {"command": cmd}},
                    mode="soft",
                    locks_fn=lambda: [],
                )
                self.assertIsNotNone(res)
                self.assertEqual(res["hookSpecificOutput"]["permissionDecision"], "deny")

        normal = AgentHooks.evaluate_pre_tool_use(
            {"tool_name": "Bash", "cwd": str(ROOT), "tool_input": {"command": "git push -u origin sinmentis/fix-branch"}},
            mode="soft",
            locks_fn=lambda: [],
        )
        self.assertIsNone(normal)

    def test_soft_nudges_fragmented_shell_and_strict_denies_it(self):
        payload = {
            "tool_name": "Bash",
            "cwd": str(ROOT),
            "tool_input": {"command": f'cd "{ROOT}" && grep -rn "LDCombat" Source/'},
        }
        soft = AgentHooks.evaluate_pre_tool_use(payload, mode="soft", locks_fn=lambda: [])
        self.assertIsNotNone(soft)
        self.assertNotIn("permissionDecision", soft["hookSpecificOutput"])
        self.assertIn("additionalContext", soft["hookSpecificOutput"])
        self.assertIn("cd", soft["hookSpecificOutput"]["additionalContext"])
        self.assertIn("Read/Grep/Glob/Edit", soft["hookSpecificOutput"]["additionalContext"])

        strict = AgentHooks.evaluate_pre_tool_use(payload, mode="strict", locks_fn=lambda: [])
        self.assertEqual(strict["hookSpecificOutput"]["permissionDecision"], "deny")

    def test_package_contention_warns_in_soft_and_blocks_in_strict(self):
        payload = {
            "tool_name": "PowerShell",
            "cwd": str(ROOT),
            "tool_input": {"command": ".\\Scripts\\PackageWin64.ps1"},
        }
        soft = AgentHooks.evaluate_pre_tool_use(payload, mode="soft", locks_fn=lambda: ["1234:dotnet.exe"])
        self.assertIn("ConflictingInstance", soft["hookSpecificOutput"]["additionalContext"])
        strict = AgentHooks.evaluate_pre_tool_use(payload, mode="strict", locks_fn=lambda: ["1234:dotnet.exe"])
        self.assertEqual(strict["hookSpecificOutput"]["permissionDecision"], "deny")


class StopAndPreCompactTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.container = Path(self.temp.name)
        self.repo = self.container / "DemoRepo"
        self.repo.mkdir()
        git(self.repo, "init", "-b", "main")
        git(self.repo, "config", "user.email", "test@example.com")
        git(self.repo, "config", "user.name", "Test")
        (self.repo / ".gitignore").write_text(".env\nBinaries/\nIntermediate/\nArtifacts/\n", encoding="utf-8")
        (self.repo / "docs").mkdir()
        (self.repo / "docs" / "Guide.md").write_text("# Guide\n", encoding="utf-8")
        git(self.repo, "add", ".")
        git(self.repo, "commit", "-m", "init")
        git(self.repo, "update-ref", "refs/remotes/origin/main", "HEAD")

    def test_stop_hook_respects_freshness_readonly_agents_and_background_tasks(self):
        # Clean repo -> no message.
        self.assertIsNone(AgentHooks.evaluate_stop({"cwd": str(self.repo)}))

        # A dirty batch gets a non-blocking handoff reminder addressed to the subagent, once.
        doc = self.repo / "docs" / "Guide.md"
        doc.write_text("# Updated\n", encoding="utf-8")
        soft = AgentHooks.evaluate_stop({"cwd": str(self.repo)})
        self.assertEqual(soft["hookSpecificOutput"]["hookEventName"], "SubagentStop")
        self.assertNotIn("systemMessage", soft)
        self.assertIsNone(AgentHooks.evaluate_stop({"cwd": str(self.repo), "stop_hook_active": True}))

        # Read-only subagents and background tasks are never nudged or blocked.
        self.assertIsNone(AgentHooks.evaluate_stop({"cwd": str(self.repo), "agent_type": "code-locator"}))
        self.assertIsNone(
            AgentHooks.evaluate_stop({"cwd": str(self.repo), "background_tasks": [{"id": "1"}]})
        )

        # A newer but unrelated record is not evidence, even after committing the change.
        verify_dir = self.repo / "Artifacts" / "Verification"
        verify_dir.mkdir(parents=True)
        rec = verify_dir / "pass.json"
        rec.write_text("{}", encoding="utf-8")
        for committed in (False, True):
            if committed:
                git(self.repo, "commit", "-am", "change")
            notice = AgentHooks.evaluate_stop({"cwd": str(self.repo)})
            self.assertIn("-Plan", notice["hookSpecificOutput"]["additionalContext"])
            self.assertNotIn("decision", notice)

    def test_hooks_degrade_gracefully_on_git_timeout(self):
        exc = subprocess.TimeoutExpired(cmd=["git"], timeout=5.0)
        with mock.patch.object(AgentHooks, "run_git", side_effect=exc):
            self.assertIn("hookSpecificOutput", AgentHooks.evaluate_stop({"cwd": str(self.repo)}))
            summary = AgentHooks.build_precompact_instructions(self.repo)
            self.assertIn("branch=unknown", summary)


class SettingsContractTest(unittest.TestCase):
    def test_claude_settings_json_is_valid_and_wires_all_hooks(self):
        data = json.loads(CLAUDE_SETTINGS.read_text(encoding="utf-8"))
        hooks = data["hooks"]
        # The hand-back reminder is wired to SubagentStop only: Stop fires on every ordinary turn.
        self.assertNotIn("Stop", hooks)
        for event in ("PreToolUse", "SubagentStop", "PreCompact"):
            self.assertIn(event, hooks)
            handler = hooks[event][0]["hooks"][0]
            self.assertEqual(handler["type"], "command")
            self.assertEqual(handler["command"], "python")
            self.assertTrue(any("AgentHooks.py" in arg for arg in handler["args"]), event)
        # Claude Code creates and removes worktrees itself; the repository adds no worktree hooks.
        self.assertFalse({"WorktreeCreate", "WorktreeRemove"} & hooks.keys())

        handler = hooks["PreToolUse"][0]["hooks"][0]
        args = [arg.replace("${CLAUDE_PROJECT_DIR}", str(ROOT)) for arg in handler["args"]]
        event = {"tool_name": "Bash", "cwd": str(ROOT), "tool_input": {"command": "git push --force"}}
        proc = subprocess.run([sys.executable, *args], input=json.dumps(event), capture_output=True,
                              text=True, encoding="utf-8", check=True)
        self.assertEqual(json.loads(proc.stdout)["hookSpecificOutput"]["permissionDecision"], "deny")


if __name__ == "__main__":
    unittest.main()

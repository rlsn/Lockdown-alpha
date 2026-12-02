import io
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import GitHooks

ROOT = Path(__file__).resolve().parents[1]
GITHUB_APP_YML = ROOT / ".github" / "github-app.yml"
GIT_HOOKS_SRC = ROOT / "Scripts" / "GitHooks.py"


def git(cwd: Path, *args: str, check: bool = True) -> subprocess.CompletedProcess:
    env = dict(os.environ)
    for key in ("GIT_DIR", "GIT_WORK_TREE", "GIT_COMMON_DIR", "GIT_INDEX_FILE"):
        env.pop(key, None)
    return subprocess.run(
        ["git", "--no-pager", "-C", str(cwd), *args],
        check=check,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=env,
    )


def make_fake_git_lfs(bin_dir: Path, capture_file: Path, exit_code: int = 0) -> None:
    helper = bin_dir / "fake_lfs.py"
    helper.write_text(
        "import json, pathlib, sys\n"
        f"out = pathlib.Path({str(capture_file)!r})\n"
        "records = json.loads(out.read_text(encoding='utf-8')) if out.is_file() else []\n"
        "records.append({'args': sys.argv[1:], 'stdin': sys.stdin.read()})\n"
        "out.write_text(json.dumps(records), encoding='utf-8')\n"
        f"sys.exit({exit_code})\n",
        encoding="utf-8",
    )
    if os.name == "nt":
        shim = bin_dir / "git-lfs.cmd"
        shim.write_text(
            f'@"{sys.executable}" -B "{helper}" %*\r\n',
            encoding="ascii",
        )
    else:
        shim = bin_dir / "git-lfs"
        shim.write_text(
            f'#!/bin/sh\nexec "{sys.executable}" -B "{helper}" "$@"\n',
            encoding="utf-8",
        )
        os.chmod(shim, 0o755)


class GitHooksRepoTestBase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.base = Path(self.temp.name)
        self.bare = self.base / "remote.git"
        self.clone = self.base / "main-clone"
        self.worktree = self.base / "linked-wt"

        git(self.base, "init", "--bare", "-b", "main", str(self.bare))
        git(self.base, "clone", str(self.bare), str(self.clone))
        git(self.clone, "config", "user.email", "test@example.com")
        git(self.clone, "config", "user.name", "Test")

        # Seed an initial commit without Scripts/GitHooks.py to represent older branches/worktrees.
        (self.clone / "README.md").write_text("# Test Repo\n", encoding="utf-8")
        git(self.clone, "add", "README.md")
        git(self.clone, "commit", "-m", "legacy base")
        self.legacy_sha = git(self.clone, "rev-parse", "HEAD").stdout.strip()

        # Commit Scripts/GitHooks.py on main and push initial history.
        (self.clone / "Scripts").mkdir()
        shutil.copy2(GIT_HOOKS_SRC, self.clone / "Scripts" / "GitHooks.py")
        git(self.clone, "add", "Scripts/GitHooks.py")
        git(self.clone, "commit", "-m", "add GitHooks.py")
        git(self.clone, "push", "-u", "origin", "main")

        # Create a linked worktree sharing clone/.git as its common git dir.
        git(self.clone, "worktree", "add", "-b", "wt-branch", str(self.worktree), "main")

    def bare_rev_parse(self, ref: str) -> str:
        proc = subprocess.run(
            ["git", "--no-pager", f"--git-dir={self.bare}", "rev-parse", ref],
            check=True,
            capture_output=True,
            text=True,
            encoding="utf-8",
        )
        return proc.stdout.strip()


class InstallAndPushHookTests(GitHooksRepoTestBase):
    def test_install_idempotency_preserves_lfs_hooks_and_legacy_worktree_fallback(self):
        hooks_dir = self.clone / ".git" / "hooks"
        preserved = {}
        for name in ("post-checkout", "post-commit", "post-merge"):
            marker = f"#!/bin/sh\n# git-lfs {name}\n"
            (hooks_dir / name).write_text(marker, encoding="utf-8")
            preserved[name] = marker

        first_path = GitHooks.install_pre_push_hook(self.clone)
        second_path = GitHooks.install_pre_push_hook(self.worktree)
        self.assertEqual(first_path, second_path)
        self.assertEqual(first_path, GitHooks.clean_win_path(hooks_dir / "pre-push"))

        raw = first_path.read_bytes()
        self.assertNotIn(b"\r\n", raw)
        self.assertTrue(raw.startswith(b"#!/bin/sh\n"))
        if os.name != "nt":
            self.assertTrue(first_path.stat().st_mode & stat.S_IXUSR)

        # core.hooksPath must remain unset and sibling LFS hooks untouched.
        hooks_cfg = git(self.clone, "config", "--local", "--get", "core.hooksPath", check=False)
        self.assertNotEqual(hooks_cfg.returncode, 0)
        for name, expected in preserved.items():
            self.assertEqual((hooks_dir / name).read_text(encoding="utf-8"), expected)

        # A parallel worktree checked out at a commit without Scripts/GitHooks.py falls back cleanly.
        legacy_wt = self.base / "legacy-wt"
        git(self.clone, "worktree", "add", "-b", "legacy-branch", str(legacy_wt), self.legacy_sha)
        self.assertFalse((legacy_wt / "Scripts" / "GitHooks.py").exists())
        (legacy_wt / "legacy.txt").write_text("from legacy branch\n", encoding="utf-8")
        git(legacy_wt, "add", "legacy.txt")
        git(legacy_wt, "commit", "-m", "legacy change")
        if shutil.which("git-lfs") is not None:
            pushed = git(legacy_wt, "push", "-u", "origin", "legacy-branch", check=False)
            self.assertEqual(pushed.returncode, 0, pushed.stderr)

    def test_allows_new_branch_fast_forward_and_delete_blocks_force_push_and_tag_overwrite(self):
        GitHooks.install_pre_push_hook(self.clone)

        # 1. Push a new branch from linked worktree -> allowed.
        (self.worktree / "feature.txt").write_text("v1\n", encoding="utf-8")
        git(self.worktree, "add", "feature.txt")
        git(self.worktree, "commit", "-m", "feature v1")
        self.assertEqual(git(self.worktree, "push", "-u", "origin", "wt-branch").returncode, 0)

        # 2. Fast-forward push -> allowed.
        (self.worktree / "feature.txt").write_text("v2\n", encoding="utf-8")
        git(self.worktree, "commit", "-am", "feature v2")
        ff_sha = git(self.worktree, "rev-parse", "HEAD").stdout.strip()
        self.assertEqual(git(self.worktree, "push", "origin", "wt-branch").returncode, 0)

        # 3. Advance origin/main and amend wt-branch so all force-push forms are non-fast-forward and blocked.
        (self.clone / "main-advance.txt").write_text("main ahead\n", encoding="utf-8")
        git(self.clone, "add", "main-advance.txt")
        git(self.clone, "commit", "-m", "advance main")
        self.assertEqual(git(self.clone, "push", "origin", "main").returncode, 0)
        main_sha = self.bare_rev_parse("refs/heads/main")

        (self.worktree / "feature.txt").write_text("rewritten\n", encoding="utf-8")
        git(self.worktree, "commit", "--amend", "-am", "rewritten feature v2")
        for push_args in (
            ("push", "--force", "origin", "wt-branch"),
            ("push", "--force-with-lease", "origin", "wt-branch"),
            ("push", "origin", "+HEAD:main"),
        ):
            with self.subTest(push_args=push_args):
                denied = git(self.worktree, *push_args, check=False)
                self.assertNotEqual(denied.returncode, 0)
                self.assertIn("AGENTS.md", denied.stderr)

        self.assertEqual(self.bare_rev_parse("refs/heads/wt-branch"), ff_sha)
        self.assertEqual(self.bare_rev_parse("refs/heads/main"), main_sha)

        # 4. Creating a new tag is allowed; overwriting an existing remote tag is blocked.
        git(self.clone, "tag", "v0.15.0-test")
        self.assertEqual(git(self.clone, "push", "origin", "refs/tags/v0.15.0-test").returncode, 0)
        original_tag_sha = self.bare_rev_parse("refs/tags/v0.15.0-test")

        (self.clone / "README.md").write_text("# Next commit\n", encoding="utf-8")
        git(self.clone, "commit", "-am", "next commit")
        git(self.clone, "tag", "-f", "v0.15.0-test")
        tag_overwrite = git(self.clone, "push", "--force", "origin", "refs/tags/v0.15.0-test", check=False)
        self.assertNotEqual(tag_overwrite.returncode, 0)
        self.assertIn("AGENTS.md", tag_overwrite.stderr)
        self.assertIn("refs/tags/v0.15.0-test", tag_overwrite.stderr)
        self.assertEqual(self.bare_rev_parse("refs/tags/v0.15.0-test"), original_tag_sha)

        # 5. Deleting a remote branch is allowed.
        deleted = git(self.clone, "push", "origin", "--delete", "wt-branch", check=False)
        self.assertEqual(deleted.returncode, 0, deleted.stderr)

    def test_pre_push_forwards_complete_stdin_to_git_lfs_and_handles_missing_lfs(self):
        (self.clone / ".gitattributes").write_text("*.uasset filter=lfs diff=lfs merge=lfs -text\n", encoding="utf-8")
        old_sha = git(self.clone, "rev-parse", "HEAD").stdout.strip()
        (self.clone / "next.txt").write_text("next\n", encoding="utf-8")
        git(self.clone, "add", ".gitattributes", "next.txt")
        git(self.clone, "commit", "-m", "enable lfs")
        new_sha = git(self.clone, "rev-parse", "HEAD").stdout.strip()

        stdin_payload = (
            f"refs/heads/main {new_sha} refs/heads/main {old_sha}\n"
            f"refs/heads/new-branch {new_sha} refs/heads/new-branch {'0' * 40}\n"
        )

        bin_dir = self.base / "fake-bin"
        bin_dir.mkdir()
        capture = self.base / "lfs-capture.json"
        make_fake_git_lfs(bin_dir, capture, exit_code=0)

        env = dict(os.environ)
        env["PATH"] = str(bin_dir) + os.pathsep + env.get("PATH", "")
        proc = subprocess.run(
            [sys.executable, "-B", str(GIT_HOOKS_SRC), "pre-push", "origin", str(self.bare), "--repo", str(self.clone)],
            input=stdin_payload,
            capture_output=True,
            text=True,
            encoding="utf-8",
            env=env,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        records = json.loads(capture.read_text(encoding="utf-8"))
        self.assertEqual(len(records), 1)
        self.assertEqual(records[0]["args"], ["pre-push", "origin", str(self.bare)])
        self.assertEqual(records[0]["stdin"], stdin_payload)

        # Non-fast-forward rejection must stop before invoking git-lfs.
        capture.unlink()
        bad_stdin = f"refs/heads/main {old_sha} refs/heads/main {new_sha}\n"
        rejected = subprocess.run(
            [sys.executable, "-B", str(GIT_HOOKS_SRC), "pre-push", "origin", str(self.bare), "--repo", str(self.clone)],
            input=bad_stdin,
            capture_output=True,
            text=True,
            encoding="utf-8",
            env=env,
        )
        self.assertEqual(rejected.returncode, 1)
        self.assertFalse(capture.exists())

        # Non-zero exit code from git-lfs is preserved.
        make_fake_git_lfs(bin_dir, capture, exit_code=7)
        lfs_fail = subprocess.run(
            [sys.executable, "-B", str(GIT_HOOKS_SRC), "pre-push", "origin", str(self.bare), "--repo", str(self.clone)],
            input=stdin_payload,
            capture_output=True,
            text=True,
            encoding="utf-8",
            env=env,
        )
        self.assertEqual(lfs_fail.returncode, 7)

        # Missing git-lfs returns exit code 2 with the standard Git LFS error.
        real_which = shutil.which
        stderr_buf = io.StringIO()
        with mock.patch.object(shutil, "which", side_effect=lambda name, *a, **kw: None if name == "git-lfs" else real_which(name, *a, **kw)):
            with mock.patch.object(sys, "stderr", stderr_buf):
                code = GitHooks.run_pre_push(self.clone, "origin", str(self.bare), stdin_data=stdin_payload)
        self.assertEqual(code, 2)
        self.assertIn("git-lfs", stderr_buf.getvalue())


class WorktreeLifecycleTests(GitHooksRepoTestBase):
    def test_session_create_copies_missing_configs_without_overwriting_or_leaking_tokens(self):
        (self.clone / ".env").write_text('LD_UE_ROOT="C:\\UE_5.8"\n', encoding="utf-8")
        local_cfg = self.clone / "Config" / "Local" / "Environment.json"
        local_cfg.parent.mkdir(parents=True)
        local_cfg.write_text('{"EngineRoot": "C:/UE_5.8"}\n', encoding="utf-8")

        secret_token = "ghs_secret_token_do_not_print_987654"
        env = dict(os.environ)
        env.update({
            "COPILOT_ROOT_PATH": str(self.clone),
            "COPILOT_WORKSPACE_PATH": str(self.worktree),
            "GH_TOKEN": secret_token,
            "COPILOT_GH_ACCOUNT_github_2E_com_tester": secret_token,
        })
        proc = subprocess.run(
            [sys.executable, "-B", str(GIT_HOOKS_SRC), "session-create", "--skip-lfs"],
            capture_output=True,
            text=True,
            encoding="utf-8",
            env=env,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertNotIn(secret_token, proc.stdout + proc.stderr)
        self.assertEqual((self.worktree / ".env").read_text(encoding="utf-8"), 'LD_UE_ROOT="C:\\UE_5.8"\n')
        self.assertEqual(
            (self.worktree / "Config" / "Local" / "Environment.json").read_text(encoding="utf-8"),
            '{"EngineRoot": "C:/UE_5.8"}\n',
        )
        self.assertTrue((self.clone / ".git" / "hooks" / "pre-push").is_file())

        # Existing worktree-local overrides must never be overwritten on subsequent runs.
        (self.worktree / ".env").write_text('LD_UE_ROOT="D:\\CustomUE"\n', encoding="utf-8")
        (self.worktree / "Config" / "Local" / "Environment.json").write_text('{"EngineRoot": "D:/CustomUE"}\n', encoding="utf-8")
        second = subprocess.run(
            [sys.executable, "-B", str(GIT_HOOKS_SRC), "session-create", "--skip-lfs"],
            capture_output=True,
            text=True,
            encoding="utf-8",
            env=env,
        )
        self.assertEqual(second.returncode, 0, second.stderr)
        self.assertEqual((self.worktree / ".env").read_text(encoding="utf-8"), 'LD_UE_ROOT="D:\\CustomUE"\n')
        self.assertEqual(
            (self.worktree / "Config" / "Local" / "Environment.json").read_text(encoding="utf-8"),
            '{"EngineRoot": "D:/CustomUE"}\n',
        )

    def test_session_archive_cleans_linked_worktree_and_refuses_main_checkout(self):
        for checkout in (self.clone, self.worktree):
            for name in GitHooks.ARCHIVE_CLEAN_DIRS:
                artifact = checkout / name / "Sub" / "file.bin"
                artifact.parent.mkdir(parents=True, exist_ok=True)
                artifact.write_bytes(b"warm-cache-bytes")
            keep = checkout / "Source" / "Keep.cpp"
            keep.parent.mkdir(parents=True, exist_ok=True)
            keep.write_text("// tracked source\n", encoding="utf-8")

        # 1. Refuses main checkout because .git is a directory (even if COPILOT_ROOT_PATH differs).
        self.assertTrue((self.clone / ".git").is_dir())
        removed_main = GitHooks.clean_archived_worktree(self.clone, self.base / "other-root")
        self.assertEqual(removed_main, [])
        for name in GitHooks.ARCHIVE_CLEAN_DIRS:
            self.assertTrue((self.clone / name / "Sub" / "file.bin").is_file(), name)

        # 2. Refuses any checkout whose resolved path equals COPILOT_ROOT_PATH (even if .git is a file).
        self.assertTrue((self.worktree / ".git").is_file())
        removed_same_root = GitHooks.clean_archived_worktree(self.worktree, self.worktree)
        self.assertEqual(removed_same_root, [])
        for name in GitHooks.ARCHIVE_CLEAN_DIRS:
            self.assertTrue((self.worktree / name / "Sub" / "file.bin").is_file(), name)

        # 3. Cleans an isolated linked worktree while leaving main checkout and source files untouched.
        env = dict(os.environ)
        env["COPILOT_ROOT_PATH"] = str(self.clone)
        env["COPILOT_WORKSPACE_PATH"] = str(self.worktree)
        proc = subprocess.run(
            [sys.executable, "-B", str(GIT_HOOKS_SRC), "session-archive"],
            capture_output=True,
            text=True,
            encoding="utf-8",
            env=env,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        for name in GitHooks.ARCHIVE_CLEAN_DIRS:
            self.assertFalse((self.worktree / name).exists(), name)
            self.assertTrue((self.clone / name / "Sub" / "file.bin").is_file(), name)
        self.assertTrue((self.worktree / "Source" / "Keep.cpp").is_file())
        self.assertTrue((self.worktree / ".git").is_file())


class GitHubAppConfigContractTest(unittest.TestCase):
    def test_github_app_yml_wires_worktree_lifecycle_without_native_builds(self):
        text = GITHUB_APP_YML.read_text(encoding="utf-8")
        self.assertIn("python -B ./Scripts/GitHooks.py session-create", text)
        self.assertIn("session.create", text)
        self.assertIn("python -B ./Scripts/GitHooks.py session-archive", text)
        self.assertIn("session.archive", text)
        self.assertIn("auto_issue_session: true", text)
        self.assertIn("remote_control: true", text)
        self.assertNotIn("BuildEditor.ps1", text)
        self.assertFalse((ROOT / ".claude" / "settings.json").exists())
        self.assertFalse((ROOT / "Scripts" / "AgentHooks.py").exists())


if __name__ == "__main__":
    unittest.main()

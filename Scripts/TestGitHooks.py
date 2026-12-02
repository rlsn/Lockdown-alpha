import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

import GitHooks

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "Scripts" / "GitHooks.py"


def git(cwd: Path, *args: str, check: bool = True) -> subprocess.CompletedProcess:
    env = {k: v for k, v in os.environ.items() if k not in ("GIT_DIR", "GIT_WORK_TREE")}
    return subprocess.run(["git", "--no-pager", "-C", str(cwd), *args], check=check, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", env=env)


class GitHooksTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.bare = self.base / "remote.git"
        self.clone = self.base / "clone"
        self.worktree = self.base / "linked"
        git(self.base, "init", "--bare", "-b", "main", str(self.bare))
        git(self.base, "clone", str(self.bare), str(self.clone))
        git(self.clone, "config", "user.email", "test@example.com")
        git(self.clone, "config", "user.name", "Test")
        (self.clone / "README.md").write_text("# Test\n", encoding="utf-8")
        git(self.clone, "add", "README.md")
        git(self.clone, "commit", "-m", "legacy base")
        self.legacy = git(self.clone, "rev-parse", "HEAD").stdout.strip()
        (self.clone / "Scripts").mkdir()
        shutil.copy2(SCRIPT, self.clone / "Scripts" / "GitHooks.py")
        git(self.clone, "add", "Scripts/GitHooks.py")
        git(self.clone, "commit", "-m", "add GitHooks.py")
        git(self.clone, "push", "-u", "origin", "main")
        git(self.clone, "worktree", "add", "-b", "feature", str(self.worktree), "main")

    def remote(self, ref: str) -> str:
        return subprocess.run(["git", f"--git-dir={self.bare}", "rev-parse", ref], check=True, capture_output=True,
                              text=True).stdout.strip()

    def fake_lfs(self) -> tuple[dict, Path]:
        """A git-lfs on PATH that records its arguments and raw stdin."""
        bin_dir = self.base / "bin"
        bin_dir.mkdir(exist_ok=True)
        record = self.base / "lfs.bin"
        (bin_dir / "fake_lfs.py").write_text(
            "import pathlib, sys\n"
            f"pathlib.Path({str(record)!r}).write_bytes(' '.join(sys.argv[1:]).encode() + b'\\0' + sys.stdin.buffer.read())\n",
            encoding="utf-8")
        if os.name == "nt":
            (bin_dir / "git-lfs.cmd").write_text(f'@"{sys.executable}" -B "{bin_dir / "fake_lfs.py"}" %*\r\n',
                                                 encoding="ascii")
        else:
            shim = bin_dir / "git-lfs"
            shim.write_text(f'#!/bin/sh\nexec "{sys.executable}" -B "{bin_dir / "fake_lfs.py"}" "$@"\n', encoding="utf-8")
            shim.chmod(0o755)
        env = dict(os.environ, PATH=str(bin_dir) + os.pathsep + os.environ["PATH"])
        return env, record

    def test_install_is_idempotent_keeps_lfs_hooks_and_refuses_a_redirected_hooks_path(self):
        hooks = self.clone / ".git" / "hooks"
        (hooks / "post-checkout").write_text("#!/bin/sh\n# git-lfs\n", encoding="utf-8")
        first = GitHooks.install(self.clone)
        self.assertEqual(GitHooks.install(self.worktree), first)
        self.assertEqual(first, GitHooks.clean_path(hooks / "pre-push"))
        self.assertTrue(first.read_bytes().startswith(b"#!/bin/sh\n"))
        self.assertNotIn(b"\r\n", first.read_bytes())
        self.assertEqual((hooks / "post-checkout").read_text(encoding="utf-8"), "#!/bin/sh\n# git-lfs\n")

        git(self.clone, "config", "core.hooksPath", str(self.base / "elsewhere"))
        with self.assertRaisesRegex(RuntimeError, "core.hooksPath"):
            GitHooks.install(self.worktree)

    @unittest.skipUnless(shutil.which("git-lfs"), "git-lfs required")
    def test_real_pushes_allow_fast_forwards_and_refuse_rewrites(self):
        GitHooks.install(self.clone)
        (self.worktree / "f.txt").write_text("1\n", encoding="utf-8")
        git(self.worktree, "add", "f.txt")
        git(self.worktree, "commit", "-m", "one")
        git(self.worktree, "push", "-u", "origin", "feature")
        (self.worktree / "f.txt").write_text("2\n", encoding="utf-8")
        git(self.worktree, "commit", "-am", "two")
        git(self.worktree, "push")
        pushed = self.remote("refs/heads/feature")

        (self.clone / "m.txt").write_text("main\n", encoding="utf-8")
        git(self.clone, "add", "m.txt")
        git(self.clone, "commit", "-m", "advance main")
        git(self.clone, "push")
        main = self.remote("refs/heads/main")
        git(self.worktree, "commit", "--amend", "-m", "rewritten")
        for args in (("--force", "origin", "feature"), ("--force-with-lease", "origin", "feature"),
                     ("origin", "+HEAD:main")):
            with self.subTest(args=args):
                denied = git(self.worktree, "push", *args, check=False)
                self.assertNotEqual(denied.returncode, 0)
                self.assertIn("AGENTS.md", denied.stderr)
        self.assertEqual((self.remote("refs/heads/feature"), self.remote("refs/heads/main")), (pushed, main))

        git(self.clone, "tag", "v1")
        git(self.clone, "push", "origin", "v1")
        git(self.clone, "commit", "--allow-empty", "-m", "later")
        git(self.clone, "tag", "-f", "v1")
        denied = git(self.clone, "push", "--force", "origin", "v1", check=False)
        self.assertIn("refs/tags/v1", denied.stderr)
        git(self.clone, "push", "origin", "--delete", "feature")

        # A branch from before Scripts/GitHooks.py falls back to the stock Git LFS hook.
        legacy = self.base / "legacy"
        git(self.clone, "worktree", "add", "-b", "legacy", str(legacy), self.legacy)
        git(legacy, "commit", "--allow-empty", "-m", "legacy change")
        git(legacy, "push", "-u", "origin", "legacy")

    def test_pre_push_forwards_raw_stdin_to_lfs_without_gitattributes(self):
        env, record = self.fake_lfs()
        env["PYTHONUTF8"] = "0"
        env.pop("PYTHONIOENCODING", None)
        old = git(self.clone, "rev-parse", "HEAD").stdout.strip()
        git(self.clone, "commit", "--allow-empty", "-m", "next")
        new = git(self.clone, "rev-parse", "HEAD").stdout.strip()
        self.assertFalse((self.clone / ".gitattributes").exists())
        updates = (f"refs/heads/main {new} refs/heads/main {old}\n"
                   f"refs/heads/功能 {new} refs/heads/功能 {'0' * 40}\n").encode("utf-8")

        def hook(stdin: bytes) -> int:
            return subprocess.run([sys.executable, "-B", str(SCRIPT), "pre-push", "origin", str(self.bare)],
                                  input=stdin, capture_output=True, cwd=self.clone, env=env).returncode

        self.assertEqual(hook(updates), 0)
        self.assertEqual(record.read_bytes(), f"pre-push origin {self.bare}".encode() + b"\0" + updates)
        record.unlink()
        self.assertEqual(hook(f"refs/heads/main {old} refs/heads/main {new}\n".encode()), 1)
        self.assertFalse(record.exists())

    def test_session_create_copies_only_missing_local_settings_without_printing_tokens(self):
        env, record = self.fake_lfs()
        (self.clone / ".env").write_text('LD_UE_ROOT="C:\\UE"\n', encoding="utf-8")
        (self.clone / "Config" / "Local").mkdir(parents=True)
        (self.clone / "Config" / "Local" / "Environment.json").write_text("{}\n", encoding="utf-8")
        (self.worktree / "Config" / "Local").mkdir(parents=True)
        (self.worktree / "Config" / "Local" / "Environment.json").write_text('{"own": 1}\n', encoding="utf-8")
        env.update(COPILOT_ROOT_PATH=str(self.clone), COPILOT_WORKSPACE_PATH=str(self.worktree),
                   GH_TOKEN="ghs_secret_value", COPILOT_GH_ACCOUNT_github_2E_com_me="ghs_secret_value")
        done = subprocess.run([sys.executable, "-B", str(SCRIPT), "session-create"], capture_output=True,
                              text=True, encoding="utf-8", env=env)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertNotIn("ghs_secret_value", done.stdout + done.stderr)
        self.assertEqual((self.worktree / ".env").read_text(encoding="utf-8"), 'LD_UE_ROOT="C:\\UE"\n')
        self.assertEqual((self.worktree / "Config/Local/Environment.json").read_text(encoding="utf-8"), '{"own": 1}\n')
        self.assertTrue(record.read_bytes().startswith(b"pull\0"))
        self.assertTrue((self.clone / ".git" / "hooks" / "pre-push").is_file())


if __name__ == "__main__":
    unittest.main()
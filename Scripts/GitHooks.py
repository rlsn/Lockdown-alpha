"""Shared Git pre-push hook that refuses non-fast-forward pushes and then runs Git LFS, plus Copilot worktree setup.

  python -B Scripts/GitHooks.py install          # write the shared hooks/pre-push wrapper (idempotent)
  python -B Scripts/GitHooks.py session-create   # .github/github-app.yml session.create
"""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(encoding="utf-8", errors="replace")

LOCAL_CONFIG_FILES = (".env", "Config/Local/Environment.json")
LFS_MISSING = ("This repository is configured for Git LFS but 'git-lfs' was not found on your path. "
               "If you no longer wish to use Git LFS, remove this hook by deleting the 'pre-push' file "
               "in the hooks directory (set by 'core.hookspath'; usually '.git/hooks').")
# Branches without Scripts/GitHooks.py keep the stock Git LFS hook behaviour.
PRE_PUSH = f"""#!/bin/sh
# Managed by Scripts/GitHooks.py: refuse non-fast-forward pushes, then run Git LFS.
root="$(git rev-parse --show-toplevel 2>/dev/null)"
if [ -n "$root" ] && [ -f "$root/Scripts/GitHooks.py" ]; then
    exec python -B "$root/Scripts/GitHooks.py" pre-push "$@"
fi
command -v git-lfs >/dev/null 2>&1 || {{ printf >&2 "\\n%s\\n\\n" "{LFS_MISSING}"; exit 2; }}
exec git lfs pre-push "$@"
"""


def clean_path(path) -> Path:
    text = str(Path(path).resolve())
    if text.startswith("\\\\?\\UNC\\"):
        return Path("\\\\" + text[8:])
    return Path(text[4:] if text.startswith("\\\\?\\") else text)


def git(repo: Path, *args: str) -> subprocess.CompletedProcess:
    # Hooks run with GIT_DIR and friends set; -C must decide the repository instead.
    env = {k: v for k, v in os.environ.items() if k not in ("GIT_DIR", "GIT_WORK_TREE", "GIT_COMMON_DIR", "GIT_INDEX_FILE")}
    return subprocess.run(["git", "--no-pager", "-C", str(clean_path(repo)), *args], capture_output=True,
                          text=True, encoding="utf-8", errors="replace", env=env)


def git_path(repo: Path, *args: str) -> Path:
    result = git(repo, "rev-parse", *args)
    if result.returncode:
        raise RuntimeError(f"git rev-parse {' '.join(args)} failed: {result.stderr.strip()}")
    path = Path(result.stdout.strip())
    return clean_path(path if path.is_absolute() else clean_path(repo) / path)


def install(repo: Path) -> Path:
    hooks = git_path(repo, "--git-common-dir") / "hooks"
    # --git-path honours core.hooksPath; a hook written elsewhere would never run.
    effective = git_path(repo, "--git-path", "hooks")
    if os.path.normcase(effective) != os.path.normcase(hooks):
        raise RuntimeError(f"core.hooksPath points Git at {effective}, so a pre-push hook in {hooks} would never run. "
                           "Unset core.hooksPath (git config --unset core.hooksPath) and install again.")
    hooks.mkdir(parents=True, exist_ok=True)
    hook = hooks / "pre-push"
    payload = PRE_PUSH.encode("utf-8")
    if not hook.is_file() or hook.read_bytes() != payload:
        hook.write_bytes(payload)
    os.chmod(hook, 0o755)
    return hook


def refusal(repo: Path, updates: bytes) -> str | None:
    """Why Git must not push these `<local ref> <local oid> <remote ref> <remote oid>` lines, or None."""
    for line in updates.decode("utf-8", errors="surrogateescape").splitlines():
        if not line.strip():
            continue
        parts = line.split()
        if len(parts) != 4:
            return f"拒绝推送：无法解析 pre-push 输入行 {line!r}。"
        _, local, remote_ref, remote = parts
        # Creating or deleting a remote ref, or pushing what it already has, rewrites nothing.
        if set(local) == {"0"} or set(remote) == {"0"} or local == remote:
            continue
        if remote_ref.startswith("refs/tags/"):
            return f"拒绝推送：AGENTS.md 禁止覆盖已有远端标签 {remote_ref}（{remote[:12]} -> {local[:12]}）。"
        if git(repo, "merge-base", "--is-ancestor", remote, local).returncode:
            return (f"拒绝推送：{remote_ref} 不是快进更新（{remote[:12]} -> {local[:12]}）。"
                    "AGENTS.md 禁止 force push（含 --force-with-lease），请先用 merge 同步或用新提交修正。")
    return None


def pre_push(args: list[str]) -> int:
    # Raw bytes: ref names are forwarded to Git LFS unchanged, whatever the console code page.
    updates = sys.stdin.buffer.read()
    reason = refusal(Path.cwd(), updates)
    if reason:
        print(reason, file=sys.stderr)
        return 1
    lfs = shutil.which("git-lfs")
    if lfs is None:
        print(f"\n{LFS_MISSING}\n", file=sys.stderr)
        return 2
    return subprocess.run([lfs, "pre-push", *args], input=updates).returncode


def session_create() -> int:
    """Copy the ignored local engine settings from the main checkout, pull LFS content and install the hook.

    Never prints the environment: the app passes GitHub tokens to this script."""
    workspace = clean_path(os.environ.get("COPILOT_WORKSPACE_PATH") or os.getcwd())
    root = os.environ.get("COPILOT_ROOT_PATH")
    if root and Path(root).is_dir() and clean_path(root) != workspace:
        for name in LOCAL_CONFIG_FILES:
            source, target = clean_path(root) / name, workspace / name
            if source.is_file() and not target.exists():
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source, target)
    lfs = shutil.which("git-lfs")
    if lfs is None:
        print(f"\n{LFS_MISSING}\n", file=sys.stderr)
        return 2
    pulled = subprocess.run([lfs, "pull"], cwd=workspace).returncode
    if pulled:
        return pulled
    install(workspace)
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="cmd", required=True)
    sub.add_parser("install").add_argument("--repo", type=Path, default=Path.cwd())
    sub.add_parser("pre-push").add_argument("lfs_args", nargs="*")
    sub.add_parser("session-create")
    args = parser.parse_args(argv)
    if args.cmd == "install":
        print(f"Installed pre-push hook: {install(args.repo)}")
        return 0
    if args.cmd == "pre-push":
        return pre_push(args.lfs_args)
    return session_create()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except RuntimeError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        sys.exit(1)
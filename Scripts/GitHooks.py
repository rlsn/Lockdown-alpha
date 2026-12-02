"""Native Git pre-push hook (blocking non-fast-forward pushes while chaining Git LFS) and Copilot worktree lifecycle helpers."""

import argparse
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys

for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(encoding="utf-8", errors="replace")

LOCAL_CONFIG_FILES = (
    ".env",
    "Config/Local/Environment.json",
)
ARCHIVE_CLEAN_DIRS = (
    "Intermediate",
    "Binaries",
    "DerivedDataCache",
    "Artifacts",
)
LFS_MISSING_MESSAGE = (
    "\nThis repository is configured for Git LFS but 'git-lfs' was not found on your path. "
    "If you no longer wish to use Git LFS, remove this hook by deleting the 'pre-push' file "
    "in the hooks directory (set by 'core.hookspath'; usually '.git/hooks').\n\n"
)
PRE_PUSH_SHELL_WRAPPER = """#!/bin/sh
# Managed by Scripts/GitHooks.py: block non-fast-forward pushes, then chain to Git LFS.
root="$(git rev-parse --show-toplevel 2>/dev/null || true)"
if [ -n "$root" ] && [ -f "$root/Scripts/GitHooks.py" ]; then
    if command -v python >/dev/null 2>&1; then
        exec python -B "$root/Scripts/GitHooks.py" pre-push "$@"
    fi
    if command -v python3 >/dev/null 2>&1; then
        exec python3 -B "$root/Scripts/GitHooks.py" pre-push "$@"
    fi
    printf >&2 "%s\\n" "pre-push: found Scripts/GitHooks.py but neither 'python' nor 'python3' is on PATH."
    exit 1
fi
command -v git-lfs >/dev/null 2>&1 || { printf >&2 "\\n%s\\n\\n" "This repository is configured for Git LFS but 'git-lfs' was not found on your path. If you no longer wish to use Git LFS, remove this hook by deleting the 'pre-push' file in the hooks directory (set by 'core.hookspath'; usually '.git/hooks')."; exit 2; }
exec git lfs pre-push "$@"
"""


def clean_win_path(path: str | os.PathLike[str]) -> Path:
    text = str(Path(path).resolve())
    if text.startswith("\\\\?\\UNC\\"):
        text = "\\\\" + text[8:]
    elif text.startswith("\\\\?\\"):
        text = text[4:]
    return Path(text)


def same_path(first: str | os.PathLike[str], second: str | os.PathLike[str]) -> bool:
    return os.path.normcase(str(clean_win_path(first))) == os.path.normcase(str(clean_win_path(second)))


def git_subprocess_env() -> dict[str, str]:
    env = dict(os.environ)
    for key in ("GIT_DIR", "GIT_WORK_TREE", "GIT_COMMON_DIR", "GIT_INDEX_FILE"):
        env.pop(key, None)
    return env


def run_git(repo: Path, *args: str, timeout: float = 30.0) -> subprocess.CompletedProcess:
    return subprocess.run(
        ["git", "--no-pager", "-C", str(clean_win_path(repo)), *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=git_subprocess_env(),
        timeout=timeout,
    )


def shared_git_dir(repo: Path) -> Path:
    repo_clean = clean_win_path(repo)
    proc = run_git(repo_clean, "rev-parse", "--git-common-dir")
    if proc.returncode != 0:
        raise RuntimeError(f"git rev-parse --git-common-dir failed: {proc.stderr.strip()}")
    raw = proc.stdout.strip()
    candidate = Path(raw)
    if not candidate.is_absolute():
        candidate = repo_clean / candidate
    return clean_win_path(candidate)


def repo_uses_lfs(repo: Path) -> bool:
    gitattributes = clean_win_path(repo) / ".gitattributes"
    if not gitattributes.is_file():
        return False
    for line in gitattributes.read_text(encoding="utf-8", errors="replace").splitlines():
        stripped = line.strip()
        if stripped and not stripped.startswith("#") and "filter=lfs" in stripped:
            return True
    return False


def is_zero_oid(oid: str) -> bool:
    return len(oid) >= 40 and set(oid) == {"0"}


def install_pre_push_hook(repo: Path) -> Path:
    common_dir = shared_git_dir(repo)
    hooks_dir = common_dir / "hooks"
    hooks_dir.mkdir(parents=True, exist_ok=True)
    hook_path = hooks_dir / "pre-push"
    payload = PRE_PUSH_SHELL_WRAPPER.encode("utf-8")
    if not hook_path.is_file() or hook_path.read_bytes() != payload:
        hook_path.write_bytes(payload)
    try:
        os.chmod(hook_path, 0o755)
    except OSError:
        pass
    return hook_path


def validate_push_lines(repo: Path, stdin_data: str) -> str | None:
    repo_clean = clean_win_path(repo)
    for raw_line in stdin_data.splitlines():
        stripped = raw_line.strip()
        if not stripped:
            continue
        parts = stripped.split()
        if len(parts) != 4:
            return f"拒绝推送：无法解析 pre-push 输入行：{stripped!r}。"
        _local_ref, local_oid, remote_ref, remote_oid = parts
        if is_zero_oid(local_oid) or is_zero_oid(remote_oid):
            continue
        if remote_ref.startswith("refs/tags/"):
            if local_oid != remote_oid:
                return (
                    f"拒绝推送：AGENTS.md 禁止覆盖已有远端标签 {remote_ref}"
                    f"（{remote_oid[:12]} -> {local_oid[:12]}）。"
                )
            continue
        if local_oid == remote_oid:
            continue
        ancestor = run_git(repo_clean, "merge-base", "--is-ancestor", remote_oid, local_oid)
        if ancestor.returncode != 0:
            return (
                f"拒绝推送：{remote_ref} 不是快进更新（{remote_oid[:12]} -> {local_oid[:12]}）。"
                "AGENTS.md 禁止 force push（含 --force-with-lease），请先用 merge 同步或用新提交修正。"
            )
    return None


def run_pre_push(
    repo: Path,
    remote: str = "",
    url: str = "",
    *,
    stdin_data: str | None = None,
    skip_lfs: bool = False,
) -> int:
    repo_clean = clean_win_path(repo)
    buffered = sys.stdin.read() if stdin_data is None else stdin_data
    rejection = validate_push_lines(repo_clean, buffered)
    if rejection is not None:
        sys.stderr.write(rejection + "\n")
        return 1

    if not skip_lfs and repo_uses_lfs(repo_clean):
        lfs_bin = shutil.which("git-lfs")
        if lfs_bin is None:
            sys.stderr.write(LFS_MISSING_MESSAGE)
            return 2
        lfs_args = [lfs_bin, "pre-push"]
        if remote:
            lfs_args.append(remote)
        if url:
            lfs_args.append(url)
        proc = subprocess.run(
            lfs_args,
            input=buffered,
            text=True,
            encoding="utf-8",
            cwd=str(repo_clean),
        )
        return proc.returncode
    return 0


def sync_worktree_configs(root_path: Path, workspace_path: Path) -> list[str]:
    copied: list[str] = []
    root_clean = clean_win_path(root_path)
    ws_clean = clean_win_path(workspace_path)
    if not root_clean.is_dir() or same_path(root_clean, ws_clean):
        return copied
    for rel in LOCAL_CONFIG_FILES:
        src = root_clean / rel
        dst = ws_clean / rel
        if src.is_file() and not dst.exists():
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
            copied.append(rel)
    return copied


def run_session_create(
    workspace: Path | None = None,
    root: Path | None = None,
    *,
    skip_lfs: bool = False,
) -> int:
    ws_raw = str(workspace) if workspace is not None else (os.environ.get("COPILOT_WORKSPACE_PATH") or os.getcwd())
    root_raw = str(root) if root is not None else (os.environ.get("COPILOT_ROOT_PATH") or "")
    ws_clean = clean_win_path(ws_raw)
    if not ws_clean.is_dir():
        sys.stderr.write("session-create: target workspace directory does not exist.\n")
        return 1

    if root_raw.strip():
        root_candidate = Path(root_raw)
        if root_candidate.is_dir():
            sync_worktree_configs(root_candidate, ws_clean)

    if not skip_lfs and repo_uses_lfs(ws_clean):
        lfs_bin = shutil.which("git-lfs")
        if lfs_bin is None:
            sys.stderr.write(LFS_MISSING_MESSAGE)
            return 2
        pull = subprocess.run([lfs_bin, "pull"], cwd=str(ws_clean))
        if pull.returncode != 0:
            return pull.returncode

    install_pre_push_hook(ws_clean)
    return 0


def _force_remove_readonly(func, path, _exc_info):
    try:
        os.chmod(path, stat.S_IWRITE)
    except OSError:
        pass
    func(path)


def is_linked_worktree(workspace: Path) -> bool:
    git_entry = workspace / ".git"
    if git_entry.is_symlink() or not git_entry.is_file():
        return False
    try:
        first_line = git_entry.read_text(encoding="utf-8", errors="replace").lstrip()
    except OSError:
        return False
    return first_line.startswith("gitdir:")


def clean_archived_worktree(workspace: Path | str | None, root: Path | str | None = None) -> list[str]:
    if workspace is None or not str(workspace).strip():
        return []
    ws_candidate = Path(workspace)
    if not ws_candidate.exists() or not ws_candidate.is_dir():
        return []
    ws_clean = clean_win_path(ws_candidate)

    if root is not None and str(root).strip():
        root_candidate = Path(root)
        if root_candidate.exists() and same_path(ws_clean, root_candidate):
            return []
        if os.path.normcase(str(ws_clean)) == os.path.normcase(str(clean_win_path(root_candidate))):
            return []

    if not is_linked_worktree(ws_clean):
        return []

    removed: list[str] = []
    for name in ARCHIVE_CLEAN_DIRS:
        target = ws_clean / name
        if target.is_symlink() or (hasattr(target, "is_junction") and target.is_junction()):
            continue
        if target.is_dir():
            shutil.rmtree(target, onerror=_force_remove_readonly)
            removed.append(name)
    return removed


def run_session_archive(workspace: Path | None = None, root: Path | None = None) -> int:
    ws_raw = str(workspace) if workspace is not None else os.environ.get("COPILOT_WORKSPACE_PATH", "")
    root_raw = str(root) if root is not None else os.environ.get("COPILOT_ROOT_PATH", "")
    removed = clean_archived_worktree(ws_raw, root_raw)
    if removed:
        print(f"Cleaned archived worktree directories: {', '.join(removed)}")
    else:
        print("Skipped worktree artifact cleanup (not an isolated linked worktree).")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_install = sub.add_parser("install", help="Install shared hooks/pre-push wrapper without altering core.hooksPath.")
    p_install.add_argument("--repo", type=Path, default=None)

    p_push = sub.add_parser("pre-push", help="Validate pushed refs and chain to git-lfs pre-push.")
    p_push.add_argument("remote", nargs="?", default="")
    p_push.add_argument("url", nargs="?", default="")
    p_push.add_argument("--repo", type=Path, default=None)
    p_push.add_argument("--skip-lfs", action="store_true")

    p_create = sub.add_parser("session-create", help="Sync local ignored config, pull LFS, and install pre-push hook.")
    p_create.add_argument("--workspace", type=Path, default=None)
    p_create.add_argument("--root", type=Path, default=None)
    p_create.add_argument("--skip-lfs", action="store_true")

    p_archive = sub.add_parser("session-archive", help="Remove heavy build directories from an archived linked worktree.")
    p_archive.add_argument("--workspace", type=Path, default=None)
    p_archive.add_argument("--root", type=Path, default=None)

    args = parser.parse_args(argv)
    if args.cmd == "install":
        hook_path = install_pre_push_hook(args.repo or Path.cwd())
        print(f"Installed pre-push hook: {hook_path}")
        return 0
    if args.cmd == "pre-push":
        return run_pre_push(
            args.repo or Path.cwd(),
            args.remote,
            args.url,
            skip_lfs=args.skip_lfs,
        )
    if args.cmd == "session-create":
        return run_session_create(args.workspace, args.root, skip_lfs=args.skip_lfs)
    return run_session_archive(args.workspace, args.root)


if __name__ == "__main__":
    sys.exit(main())

"""Claude Code hooks: block force pushes, nudge fragmented shell use and build contention, remind subagents at hand-back."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys

for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(encoding="utf-8", errors="replace")

READ_ONLY_AGENTS = frozenset({
    "Explore", "Plan", "claude-code-guide", "statusline-setup", "web-fetch",
    "code-locator", "log-summarizer", "spec-reviewer",
})
SHELL_SEARCH_RE = re.compile(
    r"^(?:grep|egrep|fgrep|rg|ripgrep|cat|head|tail|sed|awk|find|findstr|Select-String|Get-Content|gc|sls)\b"
)
CD_PREFIX_RE = re.compile(
    r"^\s*(?:cd(?:\s+/d)?|Set-Location|sl|Push-Location|pushd)\s+(\"[^\"]+\"|'[^']+'|[^;&|\r\n]+?)\s*(?:&&|;)\s*(.+)$",
    re.IGNORECASE | re.DOTALL,
)
BUILD_CMD_RE = re.compile(r"(?:BuildEditor|BuildGame|Verify|PackageWin64|RunTests)\.ps1\b", re.IGNORECASE)
DIRECT_BUILD_EDITOR_RE = re.compile(r"(?:^|[\\/\s])BuildEditor\.ps1\b", re.IGNORECASE)
PACKAGE_CMD_RE = re.compile(r"(?:^|[\\/\s])PackageWin64\.ps1\b", re.IGNORECASE)
SPLIT_SEGMENTS_RE = re.compile(r"(?:&&|\|\||;|\r?\n)")


def clean_win_path(path: Path) -> str:
    text = str(path.resolve())
    if text.startswith("\\\\?\\UNC\\"):
        return "\\\\" + text[8:]
    if text.startswith("\\\\?\\"):
        return text[4:]
    return text


def run_git(cwd: Path, *args: str, timeout: float = 15.0) -> subprocess.CompletedProcess:
    return subprocess.run(
        ["git", "--no-pager", "-C", clean_win_path(cwd), *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=timeout,
    )


def checked_git(cwd: Path, *args: str, timeout: float = 15) -> str:
    result = run_git(cwd, *args, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"git {args[0]} failed: {result.stderr.strip()}")
    return result.stdout.strip()


def strip_quotes(token: str) -> str:
    token = token.strip()
    if len(token) >= 2 and token[0] == token[-1] and token[0] in ("'", '"'):
        return token[1:-1]
    return token


def tokenize_simple(segment: str) -> list[str]:
    return [strip_quotes(m.group(0)) for m in re.finditer(r'"[^"]*"|\'[^\']*\'|\S+', segment)]


def check_force_push(command: str) -> str | None:
    for raw_seg in SPLIT_SEGMENTS_RE.split(command):
        tokens = tokenize_simple(raw_seg)
        if not tokens:
            continue
        # Strip leading ENV=val assignments.
        while tokens and re.match(r"^[A-Za-z_][A-Za-z0-9_]*=", tokens[0]):
            tokens.pop(0)
        if not tokens or Path(tokens[0]).stem.lower() != "git":
            continue
        # Find the git subcommand while skipping global git flags.
        idx = 1
        while idx < len(tokens):
            tok = tokens[idx]
            if tok in ("-C", "-c", "--git-dir", "--work-tree", "--namespace"):
                idx += 2
                continue
            if tok.startswith("-"):
                idx += 1
                continue
            break
        if idx >= len(tokens) or tokens[idx] != "push":
            continue
        push_args = tokens[idx + 1:]
        for arg in push_args:
            if arg in ("-f", "--force") or arg.startswith(("--force-with-lease", "--force-if-includes")):
                return "AGENTS.md 禁止 force push（含 --force-with-lease）。请使用 merge 同步或新增提交修正。"
            if arg.startswith("-") and not arg.startswith("--") and "f" in arg[1:]:
                return "AGENTS.md 禁止 force push（-f）。请使用 merge 同步或新增提交修正。"
            if arg.startswith("+") and len(arg) > 1 and not arg.startswith("+="):
                return f"AGENTS.md 禁止强制引用推送（{arg}）。请使用普通快进推送或 merge。"
    return None


def detect_fragmented_shell(command: str, cwd: Path) -> str | None:
    stripped = command.strip()
    if not stripped or "\n" in stripped:
        return None
    notes = []
    body = stripped
    cd_match = CD_PREFIX_RE.match(stripped)
    if cd_match:
        target_raw, remainder = strip_quotes(cd_match.group(1)), cd_match.group(2).strip()
        try:
            resolved_cd = Path(clean_win_path((cwd / target_raw).resolve()))
            if resolved_cd == Path(clean_win_path(cwd)):
                notes.append("当前工作目录已是目标路径，无需在每条命令前重复 `cd <repo> &&`。")
        except OSError:
            pass
        body = remainder

    # Only flag single-shot text search / file read / sed commands without multi-step chaining or pipes from tools.
    if not any(sep in body for sep in ("&&", "||", ";", "|")):
        if SHELL_SEARCH_RE.match(body):
            notes.append(
                "单行 shell 文本检索/读改（grep/rg/cat/sed/find）每次都会重读完整会话上下文；"
                "优先在同一轮并行调用内置 Read/Grep/Glob/Edit，或合并成一次 Python 脚本批处理。"
            )
    return " ".join(notes) if notes else None


def active_engine_locks() -> list[str]:
    if os.name != "nt":
        return []
    probe = (
        "Get-CimInstance Win32_Process -Filter \"Name='dotnet.exe' OR Name='AutomationTool.exe'\" "
        "-ErrorAction SilentlyContinue | "
        "Where-Object { $_.CommandLine -match 'UnrealBuildTool\\.dll|AutomationTool' } | "
        "ForEach-Object { \"$($_.ProcessId):$($_.Name)\" }"
    )
    try:
        proc = subprocess.run(
            ["powershell.exe", "-NoProfile", "-Command", probe],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=3.0,
        )
        if proc.returncode == 0:
            return [line.strip() for line in proc.stdout.splitlines() if line.strip()]
    except (OSError, subprocess.TimeoutExpired):
        pass
    return []


def check_build_contention(command: str, locks_fn=active_engine_locks) -> tuple[bool, str | None]:
    if not BUILD_CMD_RE.search(command):
        return False, None
    notes = []
    is_package = bool(PACKAGE_CMD_RE.search(command))
    if DIRECT_BUILD_EDITOR_RE.search(command) and "Verify.ps1" not in command:
        notes.append("本批收尾运行一次 `.\\Scripts\\Verify.ps1` 即可自动执行增量 BuildEditor.ps1，无需单独先跑 BuildEditor。")
    locks = locks_fn()
    if locks:
        joined = ", ".join(locks)
        if is_package:
            return True, (
                f"检测到本机正在运行 UBT/UAT（{joined}）。PackageWin64.ps1 不带 -WaitMutex，"
                "并发执行会立即因 ConflictingInstance 失败，请等待当前构建/打包结束后串行执行。"
            )
        notes.append(f"检测到本机已有构建进程（{joined}）；共享引擎全局互斥锁最多允许 1 个编译运行。")
    return False, (" ".join(notes) if notes else None)


def evaluate_pre_tool_use(payload: dict, mode: str = "soft", locks_fn=active_engine_locks) -> dict | None:
    tool_name = payload.get("tool_name", "")
    if tool_name not in ("Bash", "PowerShell"):
        return None
    command = (payload.get("tool_input") or {}).get("command") or ""
    if not command.strip():
        return None
    cwd = Path(payload.get("cwd") or os.getcwd())
    force_reason = check_force_push(command)
    if force_reason:
        return {
            "hookSpecificOutput": {
                "hookEventName": "PreToolUse",
                "permissionDecision": "deny",
                "permissionDecisionReason": force_reason,
            }
        }

    package_conflict, build_note = check_build_contention(command, locks_fn=locks_fn)
    if package_conflict and mode == "strict":
        return {
            "hookSpecificOutput": {
                "hookEventName": "PreToolUse",
                "permissionDecision": "deny",
                "permissionDecisionReason": build_note,
            }
        }

    frag_note = detect_fragmented_shell(command, cwd)
    if frag_note and mode == "strict":
        return {
            "hookSpecificOutput": {
                "hookEventName": "PreToolUse",
                "permissionDecision": "deny",
                "permissionDecisionReason": frag_note,
            }
        }

    combined = " ".join(part for part in (frag_note, build_note) if part)
    if combined:
        return {
            "hookSpecificOutput": {
                "hookEventName": "PreToolUse",
                "additionalContext": combined,
            }
        }
    return None


def handoff_notice(cwd: Path) -> str | None:
    # Only Verify should hash inputs or attest to a pass.
    base = "origin/main"
    try:
        dirty = checked_git(cwd, "status", "--porcelain", timeout=5)
        if not dirty:
            diff = run_git(cwd, "diff", "--quiet", f"{base}...HEAD", "--", timeout=5)
            if diff.returncode == 0:
                return None
            if diff.returncode != 1:
                return "无法与 origin/main 比较；验证状态未知。"
    except (OSError, RuntimeError, subprocess.SubprocessError):
        return "读取工作区状态失败；验证状态未知。"
    return ("交回时用 Verify.ps1 -Plan 和本批相同的 -Base、-Filter 核对检查项、缓存键与日志，"
            "没有匹配证据的检查标为未验证。此提醒不判断是否通过。")


def evaluate_stop(payload: dict) -> dict | None:
    if payload.get("stop_hook_active"):
        return None
    if payload.get("background_tasks"):
        return None
    if payload.get("permission_mode") == "plan":
        return None
    agent_type = payload.get("agent_type") or ""
    if agent_type in READ_ONLY_AGENTS:
        return None

    cwd = Path(payload.get("cwd") or os.getcwd())
    notice = handoff_notice(cwd)
    if not notice:
        return None
    # additionalContext reaches the subagent itself; systemMessage would only be shown to the user.
    return {
        "hookSpecificOutput": {
            "hookEventName": "SubagentStop",
            "additionalContext": f"[交回自检提醒] {notice}",
        }
    }


def build_precompact_instructions(cwd: Path) -> str:
    branch, sha, dirty_count = "unknown", "unknown", "unknown"
    try:
        branch_proc = run_git(cwd, "rev-parse", "--abbrev-ref", "HEAD", timeout=5.0)
        sha_proc = run_git(cwd, "rev-parse", "--short", "HEAD", timeout=5.0)
        status_proc = run_git(
            cwd, "status", "--short", "--untracked-files=normal",
            "--", "Source", "SourceData", "Scripts", "docs", "AGENTS.md", "CLAUDE.md", "README.md",
            timeout=6.0,
        )
        if branch_proc.returncode == 0:
            branch = branch_proc.stdout.strip()
        if sha_proc.returncode == 0:
            sha = sha_proc.stdout.strip()
        if status_proc.returncode == 0:
            dirty_count = len([ln for ln in status_proc.stdout.splitlines() if ln.strip()])
    except (OSError, subprocess.SubprocessError):
        pass
    return (
        f"Preserve exact Lockdown handoff state across compaction (cwd={clean_win_path(cwd)}, "
        f"branch={branch}, head={sha}, scoped_dirty_paths={dirty_count}):\n"
        "1. Keep the assigned base SHA, allowed files, required behavior and evidence; link the approved issue.\n"
        "2. Keep public C++ header signatures, SourceData schema/contract changes, and commit SHAs.\n"
        "3. Keep exact Verify.ps1 / RunTests.ps1 / scenario status (passed, failed, unrun separated).\n"
        "4. Keep remaining checklist items and active blockers.\n"
        "5. Drop raw grep/read file dumps, superseded error logs, and exploratory dead ends."
    )


def read_stdin_json() -> dict:
    raw = sys.stdin.read().strip()
    return json.loads(raw) if raw else {}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)
    p_pre = sub.add_parser("pre-tool-use")
    p_pre.add_argument("--mode", choices=("soft", "strict"), default="soft")
    sub.add_parser("stop")
    sub.add_parser("pre-compact")
    args = parser.parse_args(argv)

    if args.cmd == "pre-tool-use":
        out = evaluate_pre_tool_use(read_stdin_json(), mode=args.mode)
    elif args.cmd == "stop":
        out = evaluate_stop(read_stdin_json())
    else:
        payload = read_stdin_json()
        print(build_precompact_instructions(Path(payload.get("cwd") or os.getcwd())))
        return 0
    if out is not None:
        print(json.dumps(out, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    sys.exit(main())

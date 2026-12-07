"""Fast static checks for repository documentation and agent instructions."""

import argparse
import os
from pathlib import Path
import re
import sys
import unicodedata
import urllib.parse

for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(encoding="utf-8", errors="replace")

ROOT = Path(__file__).resolve().parents[1]
MAX_AGENTS_LINES = 120
IGNORED_DIRS = frozenset({
    ".git", ".vs", ".idea",
    "Artifacts", "Binaries", "DerivedDataCache", "Intermediate", "PackagedBuilds", "Saved", "TestResults",
    "__pycache__",
})
FENCE_RE = re.compile(r"^\s{0,3}(`{3,}|~{3,})")
HEADING_RE = re.compile(r"^\s{0,3}#{1,6}\s+(.+?)\s*#*\s*$")
INLINE_CODE_RE = re.compile(r"(`+)([^`]|(?!\1)`)*\1")
LINK_RE = re.compile(
    r"!?\[(?:[^\[\]\\]|\\.)*\]\(\s*(<[^>]+>|[^()\s]+(?:\([^()\s]*\)[^()\s]*)*)(?:\s+(?:\"[^\"]*\"|'[^']*'))?\s*\)"
)
REF_DEF_RE = re.compile(r"^\s{0,3}\[[^\]]+\]:\s*(<[^>]+>|\S+)")
EXTERNAL_SCHEMES = ("http://", "https://", "mailto:", "tel:")
LOCAL_PATH_RE = re.compile(
    r"(?:[A-Za-z]:\\[Uu]sers\\|[A-Za-z]:/[Uu]sers/|(?<![A-Za-z0-9_])/Users/[A-Za-z0-9_.-]+/|(?<![A-Za-z0-9_])/home/[A-Za-z0-9_.-]+/)"
)


def iter_markdown_files(root: Path) -> list[Path]:
    found = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = sorted(d for d in dirnames if d not in IGNORED_DIRS)
        rel_posix = Path(dirpath).relative_to(root).as_posix()
        if rel_posix == ".claude":
            dirnames[:] = [d for d in dirnames if d != "worktrees"]
        if rel_posix == "Content/ThirdParty/Fab" or rel_posix.startswith("Content/ThirdParty/Fab/"):
            dirnames[:] = []
            continue
        for name in sorted(filenames):
            if name.lower().endswith((".md", ".mdc")) or name == ".cursorrules":
                found.append(Path(dirpath) / name)
    return found


def iter_non_fenced_lines(text: str):
    fence_char = ""
    fence_len = 0
    for lineno, line in enumerate(text.splitlines(), 1):
        match = FENCE_RE.match(line)
        if match:
            token = match.group(1)
            if not fence_char:
                fence_char, fence_len = token[0], len(token)
                continue
            if token[0] == fence_char and len(token) >= fence_len and not line.lstrip()[len(token):].strip():
                fence_char, fence_len = "", 0
                continue
        if not fence_char:
            yield lineno, line


def heading_slug(raw: str) -> str:
    # Unwrap inline links/images and backtick spans while keeping their visible text, matching GitHub heading IDs.
    text = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", raw)
    text = re.sub(r"`+([^`]*)`+", r"\1", text)
    text = re.sub(r"[*~]+", "", text)
    chars = []
    for ch in text.strip().lower():
        if ch == " ":
            chars.append("-")
        elif ch in ("-", "_") or unicodedata.category(ch)[0] in ("L", "N"):
            chars.append(ch)
    return "".join(chars)


def collect_slugs(text: str) -> set[str]:
    slugs: set[str] = set()
    counts: dict[str, int] = {}
    for _, line in iter_non_fenced_lines(text):
        match = HEADING_RE.match(line)
        if not match:
            continue
        base = heading_slug(match.group(1))
        if not base:
            continue
        index = counts.get(base, 0)
        counts[base] = index + 1
        slugs.add(base if index == 0 else f"{base}-{index}")
    return slugs


def resolve_lexical(base_dir: Path, rel_link: str) -> Path:
    return Path(os.path.normpath(str(base_dir / rel_link)))


def exact_case_exists(root: Path, target: Path) -> bool:
    try:
        rel = target.relative_to(root)
    except ValueError:
        return False
    current = root
    for part in rel.parts:
        if not current.is_dir():
            return False
        if part not in os.listdir(current):
            return False
        current = current / part
    return current.exists()


def iter_links(text: str):
    for lineno, line in iter_non_fenced_lines(text):
        cleaned = INLINE_CODE_RE.sub("", line)
        for match in LINK_RE.finditer(cleaned):
            raw = match.group(1).strip()
            yield lineno, (raw[1:-1].strip() if raw.startswith("<") and raw.endswith(">") else raw)
        ref_match = REF_DEF_RE.match(cleaned)
        if ref_match:
            raw = ref_match.group(1).strip()
            yield lineno, (raw[1:-1].strip() if raw.startswith("<") and raw.endswith(">") else raw)


def check_repo(root: Path) -> tuple[list[str], int]:
    root = root.resolve()
    errors: list[str] = []
    files = iter_markdown_files(root)
    texts: dict[Path, str] = {}
    for path in files:
        texts[path.resolve()] = path.read_text(encoding="utf-8")

    agents = root / "AGENTS.md"
    if agents.is_file():
        line_count = len(texts[agents.resolve()].splitlines())
        if line_count > MAX_AGENTS_LINES:
            errors.append(
                f"AGENTS.md:1: {line_count} lines exceeds budget {MAX_AGENTS_LINES}; keep entry routing concise and move domain details to docs/systems/."
            )
        claude = root / "CLAUDE.md"
        if claude.is_file() and texts[claude.resolve()].strip() != "@AGENTS.md":
            errors.append("CLAUDE.md:1: must stay '@AGENTS.md' so AI entry instructions have a single source of truth.")

    slug_cache: dict[Path, set[str]] = {}

    def slugs_for(target: Path) -> set[str]:
        resolved = target.resolve()
        if resolved not in slug_cache:
            body = texts.get(resolved)
            if body is None:
                body = resolved.read_text(encoding="utf-8")
            slug_cache[resolved] = collect_slugs(body)
        return slug_cache[resolved]

    for path in files:
        resolved_self = path.resolve()
        rel_self = resolved_self.relative_to(root).as_posix()
        body = texts[resolved_self]

        if not rel_self.startswith("Content/ThirdParty/"):
            for lineno, line in enumerate(body.splitlines(), 1):
                if LOCAL_PATH_RE.search(line):
                    errors.append(f"{rel_self}:{lineno}: contains machine-specific user path; use repo-relative paths or placeholders.")

        for lineno, target in iter_links(body):
            if not target or target.startswith(EXTERNAL_SCHEMES):
                continue
            path_part, sep, fragment = target.partition("#")
            path_part = urllib.parse.unquote(path_part)
            fragment = urllib.parse.unquote(fragment).strip().lower()
            if path_part:
                if Path(path_part).is_absolute() or re.match(r"^[A-Za-z]:", path_part):
                    errors.append(f"{rel_self}:{lineno}: absolute link path '{target}' is not portable.")
                    continue
                lexical_dest = resolve_lexical(resolved_self.parent, path_part)
                if not lexical_dest.is_relative_to(root):
                    errors.append(f"{rel_self}:{lineno}: link '{target}' escapes repository root.")
                    continue
                if not exact_case_exists(root, lexical_dest):
                    errors.append(f"{rel_self}:{lineno}: broken or wrong-case relative link '{target}'.")
                    continue
                dest = lexical_dest.resolve()
            else:
                dest = resolved_self

            if sep and fragment and dest.is_file() and (
                dest.suffix.lower() in (".md", ".mdc") or dest.name == ".cursorrules"
            ):
                if fragment not in slugs_for(dest):
                    rel_dest = dest.relative_to(root).as_posix()
                    errors.append(f"{rel_self}:{lineno}: missing heading anchor '#{fragment}' in {rel_dest}.")

    return errors, len(files)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    args = parser.parse_args()
    errors, count = check_repo(args.root)
    if errors:
        for item in errors:
            print(f"ERROR: {item}", file=sys.stderr)
        return 1
    print(f"Documentation check passed ({count} Markdown files).")
    return 0


if __name__ == "__main__":
    sys.exit(main())

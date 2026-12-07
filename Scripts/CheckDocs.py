"""Fast static checks for repository documentation and agent instructions."""

import argparse
import codecs
from dataclasses import dataclass
import json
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


JSON_SCHEMA_VERSION = 1


@dataclass(frozen=True)
class Diagnostic:
    path: str
    line: int
    code: str
    message: str

    def format(self) -> str:
        return f"{self.path}:{self.line}: {self.message}"

    def sort_key(self) -> tuple[str, int, str, str]:
        return self.path, self.line, self.code, self.message

    def to_json(self) -> dict:
        return {"path": self.path, "line": self.line, "code": self.code, "message": self.message}


class DocumentReadError(Exception):
    def __init__(self, line: int, reason: str):
        super().__init__(reason)
        self.line = line
        self.reason = reason


def read_document(path: Path) -> str:
    try:
        data = path.read_bytes()
    except OSError as exc:
        raise DocumentReadError(1, f"cannot read file: {exc.strerror or exc}") from exc
    bom_length = len(codecs.BOM_UTF8) if data.startswith(codecs.BOM_UTF8) else 0
    data = data[bom_length:]
    try:
        return data.decode("utf-8")
    except UnicodeDecodeError as exc:
        line = data.count(b"\n", 0, exc.start) + 1
        raise DocumentReadError(line, f"file is not valid UTF-8 (byte offset {exc.start + bom_length}: {exc.reason}).") from exc


def iter_markdown_files(root: Path, onerror=None) -> list[Path]:
    found = []
    for dirpath, dirnames, filenames in os.walk(root, onerror=onerror):
        dirnames[:] = sorted(d for d in dirnames if d not in IGNORED_DIRS)
        rel_posix = Path(dirpath).relative_to(root).as_posix()
        if rel_posix == ".claude":
            dirnames[:] = [d for d in dirnames if d != "worktrees"]
        if rel_posix == "Content/ThirdParty":
            dirnames[:] = [d for d in dirnames if d != "Fab"]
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


def collect_diagnostics(root: Path) -> tuple[list[Diagnostic], int]:
    """Return diagnostics in detection order plus the number of discovered document candidates."""
    if not root.is_dir():
        reason = "does not exist" if not root.exists() else "is not a directory"
        return [Diagnostic(".", 1, "invalid-root", f"documentation root '{root}' {reason}.")], 0
    try:
        root = root.resolve()
    except (OSError, RuntimeError) as exc:
        return [Diagnostic(".", 1, "invalid-root", f"cannot resolve documentation root '{root}': {exc}")], 0
    diagnostics: list[Diagnostic] = []

    def report_walk_error(exc: OSError) -> None:
        try:
            path = Path(exc.filename).relative_to(root).as_posix() if exc.filename else "."
        except ValueError:
            path = "."
        diagnostics.append(Diagnostic(path, 1, "read-error", f"cannot read directory: {exc.strerror or exc}"))

    files = iter_markdown_files(root, onerror=report_walk_error)
    texts: dict[Path, str] = {}
    unreadable: set[Path] = set()
    resolved_documents: dict[Path, Path] = {}

    def report_read_error(resolved: Path, exc: DocumentReadError) -> None:
        unreadable.add(resolved)
        diagnostics.append(Diagnostic(resolved.relative_to(root).as_posix(), exc.line, "read-error", exc.reason))

    for path in files:
        try:
            resolved = path.resolve()
        except (OSError, RuntimeError) as exc:
            diagnostics.append(Diagnostic(path.relative_to(root).as_posix(), 1, "read-error",
                                          f"cannot resolve document path: {exc}"))
            continue
        if not resolved.is_relative_to(root):
            diagnostics.append(Diagnostic(
                path.relative_to(root).as_posix(), 1, "outside-link",
                "document resolves outside repository root.",
            ))
            continue
        resolved_documents[path] = resolved
        try:
            texts[resolved] = read_document(path)
        except DocumentReadError as exc:
            report_read_error(resolved, exc)

    agents = root / "AGENTS.md"
    if agents.is_file():
        agents_resolved = resolved_documents.get(agents)
        agents_text = texts.get(agents_resolved) if agents_resolved is not None else None
        if agents_text is not None:
            line_count = len(agents_text.splitlines())
            if line_count > MAX_AGENTS_LINES:
                diagnostics.append(Diagnostic(
                    "AGENTS.md", 1, "entry-budget",
                    f"{line_count} lines exceeds budget {MAX_AGENTS_LINES}; keep entry routing concise and move domain details to docs/systems/.",
                ))
        claude = root / "CLAUDE.md"
        claude_resolved = resolved_documents.get(claude) if claude.is_file() else None
        claude_text = texts.get(claude_resolved) if claude_resolved is not None else None
        if claude_text is not None and claude_text.strip() != "@AGENTS.md":
            diagnostics.append(Diagnostic(
                "CLAUDE.md", 1, "entry-alias",
                "must stay '@AGENTS.md' so AI entry instructions have a single source of truth.",
            ))

    slug_cache: dict[Path, set[str] | None] = {}

    def text_for(resolved: Path) -> str | None:
        if resolved not in texts and resolved not in unreadable:
            try:
                texts[resolved] = read_document(resolved)
            except DocumentReadError as exc:
                report_read_error(resolved, exc)
        return texts.get(resolved)

    def slugs_for(resolved: Path) -> set[str] | None:
        if resolved not in slug_cache:
            body = text_for(resolved)
            slug_cache[resolved] = None if body is None else collect_slugs(body)
        return slug_cache[resolved]

    for path in files:
        resolved_self = resolved_documents.get(path)
        if resolved_self is None:
            continue
        rel_self = resolved_self.relative_to(root).as_posix()
        body = texts.get(resolved_self)
        if body is None:
            continue

        if not rel_self.startswith("Content/ThirdParty/"):
            for lineno, line in enumerate(body.splitlines(), 1):
                if LOCAL_PATH_RE.search(line):
                    diagnostics.append(Diagnostic(
                        rel_self, lineno, "local-path",
                        "contains machine-specific user path; use repo-relative paths or placeholders.",
                    ))

        for lineno, target in iter_links(body):
            if not target or target.startswith(EXTERNAL_SCHEMES):
                continue
            path_part, sep, fragment = target.partition("#")
            path_part = urllib.parse.unquote(path_part)
            fragment = urllib.parse.unquote(fragment).strip().lower()
            if path_part:
                if Path(path_part).is_absolute() or re.match(r"^[A-Za-z]:", path_part):
                    diagnostics.append(Diagnostic(rel_self, lineno, "absolute-link", f"absolute link path '{target}' is not portable."))
                    continue
                lexical_dest = resolve_lexical(resolved_self.parent, path_part)
                if not lexical_dest.is_relative_to(root):
                    diagnostics.append(Diagnostic(rel_self, lineno, "outside-link", f"link '{target}' escapes repository root."))
                    continue
                try:
                    if not exact_case_exists(root, lexical_dest):
                        diagnostics.append(Diagnostic(rel_self, lineno, "missing-link", f"broken or wrong-case relative link '{target}'."))
                        continue
                    dest = lexical_dest.resolve()
                except (OSError, RuntimeError) as exc:
                    diagnostics.append(Diagnostic(rel_self, lineno, "read-error",
                                                  f"cannot inspect link '{target}': {exc}"))
                    continue
                if not dest.is_relative_to(root):
                    diagnostics.append(Diagnostic(rel_self, lineno, "outside-link", f"link '{target}' escapes repository root."))
                    continue
            else:
                dest = resolved_self

            if not (sep and fragment and dest.is_file()):
                continue
            if dest.suffix.lower() in (".md", ".mdc") or dest.name == ".cursorrules":
                slugs = slugs_for(dest)
                if slugs is not None and fragment not in slugs:
                    rel_dest = dest.relative_to(root).as_posix()
                    diagnostics.append(Diagnostic(
                        rel_self, lineno, "missing-anchor", f"missing heading anchor '#{fragment}' in {rel_dest}."
                    ))
            elif match := re.fullmatch(r"l([0-9]+)(?:-l([0-9]+))?", fragment):
                source = text_for(dest)
                if source is None:
                    continue
                line_count = len(source.splitlines())
                try:
                    valid_range = 1 <= int(match[1]) <= int(match[2] or match[1]) <= line_count
                except ValueError:
                    valid_range = False
                if not valid_range:
                    diagnostics.append(Diagnostic(
                        rel_self, lineno, "missing-anchor",
                        f"invalid source line anchor '#{fragment}' in {dest.relative_to(root).as_posix()} ({line_count} lines).",
                    ))

    return diagnostics, len(files)


def check_repo(root: Path) -> tuple[list[str], int]:
    diagnostics, count = collect_diagnostics(root)
    return [item.format() for item in diagnostics], count


def json_report(diagnostics: list[Diagnostic], count: int) -> str:
    ordered = sorted(diagnostics, key=Diagnostic.sort_key)
    report = {"version": JSON_SCHEMA_VERSION, "checked_files": count, "diagnostics": [d.to_json() for d in ordered]}
    return json.dumps(report, ensure_ascii=False)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--json", action="store_true", help="write one machine-readable JSON report to stdout")
    args = parser.parse_args(argv)
    if args.json:
        diagnostics, count = collect_diagnostics(args.root)
        sys.stdout.write(json_report(diagnostics, count) + "\n")
        sys.stdout.flush()
        return 1 if diagnostics else 0
    errors, count = check_repo(args.root)
    if errors:
        for item in errors:
            print(f"ERROR: {item}", file=sys.stderr)
        return 1
    print(f"Documentation check passed ({count} Markdown files).")
    return 0


if __name__ == "__main__":
    sys.exit(main())

import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import CheckDocs


class CheckDocsTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def write(self, name: str, text: str) -> Path:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        return path

    @unittest.skipUnless(sys.platform == "win32", "Windows short paths required")
    def test_failure_checks_work_with_short_temporary_paths(self):
        import ctypes

        long_path = self.root / "Long temporary directory for documentation tests"
        long_path.mkdir()
        short = ctypes.create_unicode_buffer(32768)
        length = ctypes.windll.kernel32.GetShortPathNameW(str(long_path), short, len(short))
        if not length or short.value == str(long_path):
            self.skipTest("8.3 short names unavailable")
        env = os.environ.copy()
        env["TEMP"] = env["TMP"] = short.value
        result = subprocess.run(
            [sys.executable, "-B", "-m", "unittest",
             "TestCheckDocs.CheckDocsTests.test_document_resolution_failure_is_a_read_error",
             "TestCheckDocs.CheckDocsTests.test_resolved_document_cannot_leave_repository",
             "TestCheckDocs.CheckDocsTests.test_inaccessible_directory_fails_instead_of_skipping_its_documents"],
            cwd=Path(__file__).parent, env=env, capture_output=True, text=True, encoding="utf-8", timeout=30,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_valid_links_chinese_anchors_and_code_blocks_pass(self):
        self.write("AGENTS.md", "# AI 入口\n\n见 [开发指南](docs/DEVELOPMENT.md#任务管理issuemilestoneproject)。\n")
        self.write("CLAUDE.md", "@AGENTS.md\n")
        self.write(
            "docs/DEVELOPMENT.md",
            "# 开发指南\n\n"
            "## 任务管理：Issue、Milestone、Project\n\n"
            "行内示例 `[假链接](missing.md#none)` 不检查。\n\n"
            "```markdown\n"
            "[代码块假链接](also-missing.md)\n"
            "```\n\n"
            "## 重复标题\n\n"
            "## 重复标题\n\n"
            "自引用 [第二节](#重复标题-1) 与图片 ![图](img/sample.png)。\n",
        )
        self.write("docs/img/sample.png", "png")
        errors, count = CheckDocs.check_repo(self.root)
        self.assertEqual(errors, [])
        self.assertEqual(count, 3)

    def test_broken_file_wrong_case_and_missing_anchor_fail(self):
        self.write("docs/Guide.md", "# 指南\n\n## 真实小节\n")
        self.write(
            "README.md",
            "# 入口\n\n"
            "- [缺文件](docs/Missing.md)\n"
            "- [大小写错](docs/guide.md)\n"
            "- [缺锚点](docs/Guide.md#不存在)\n"
            "- [越界](../outside.md)\n",
        )
        errors, _ = CheckDocs.check_repo(self.root)
        self.assertEqual(len(errors), 4, errors)
        self.assertTrue(any("docs/Missing.md" in e for e in errors))
        self.assertTrue(any("docs/guide.md" in e for e in errors))
        self.assertTrue(any("#不存在" in e for e in errors))
        self.assertTrue(any("escapes repository root" in e for e in errors))

    def test_machine_local_path_and_entry_budget_fail(self):
        self.write("AGENTS.md", "\n".join(f"- line {i}" for i in range(CheckDocs.MAX_AGENTS_LINES + 5)) + "\n")
        self.write("CLAUDE.md", "# Drifted copy\n")
        self.write("docs/Note.md", "路径 `C:\\Users\\alice\\UE_5.8` 与 `/Users/bob/Lockdown/` 不应入库。\n")
        self.write("Artifacts/Ignored.md", "[坏链接](nowhere.md) C:\\Users\\alice\\ok\n")
        errors, count = CheckDocs.check_repo(self.root)
        self.assertEqual(count, 3)
        self.assertTrue(any("exceeds budget" in e for e in errors), errors)
        self.assertTrue(any("CLAUDE.md" in e for e in errors), errors)
        self.assertTrue(any("docs/Note.md:1" in e for e in errors), errors)

    def test_repository_docs_pass(self):
        errors, _ = CheckDocs.check_repo(CheckDocs.ROOT)
        self.assertEqual(errors, [])

    def test_agent_instructions_are_checked_without_entering_nested_worktrees(self):
        names = (
            ".claude/agents/reviewer.md", ".claude/rules/domain.md",
            ".github/skills/example/SKILL.md", ".github/instructions/domain.instructions.md",
            ".cursor/rules/domain.mdc", ".cursorrules",
            ".agents/skills/example/SKILL.md", ".codex/AGENTS.md", ".gemini/GEMINI.md",
        )
        for name in names:
            self.write(name, "[missing](missing.md)\n")
        self.write(".claude/worktrees/other/AGENTS.md", "[also missing](missing.md)\n")
        self.write("Artifacts/AGENTS.md", "[also missing](missing.md)\n")
        errors, count = CheckDocs.check_repo(self.root)
        self.assertEqual(count, len(names))
        self.assertEqual(len(errors), len(names), errors)
        for name in names:
            self.assertTrue(any(error.startswith(name + ":1:") for error in errors), name)

    def test_cursor_rule_links_check_heading_anchors(self):
        self.write(".cursor/rules/domain.mdc", "---\ndescription: Domain\n---\n# Domain\n")
        self.write(".cursorrules", "# Rules\n")
        self.write("README.md", "[valid](.cursor/rules/domain.mdc#domain)\n"
                   "[invalid](.cursor/rules/domain.mdc#missing)\n"
                   "[legacy](.cursorrules#missing)\n")
        errors, _ = CheckDocs.check_repo(self.root)
        self.assertEqual(len(errors), 2, errors)
        self.assertTrue(all("missing heading anchor" in error for error in errors), errors)

    def test_restricted_asset_directory_is_not_enumerated(self):
        self.write("README.md", "# Visible\n")
        self.write("Content/ThirdParty/Fab/Pack/README.md", "[ignored](missing.md)\n")
        restricted = self.root / "Content/ThirdParty/Fab"
        scandir = CheckDocs.os.scandir

        def scan(path):
            if Path(path) == restricted:
                raise AssertionError("must not enumerate restricted assets")
            return scandir(path)

        with mock.patch.object(CheckDocs.os, "scandir", side_effect=scan):
            errors, count = CheckDocs.check_repo(self.root)
        self.assertEqual((errors, count), ([], 1))

    def run_main(self, *args: str) -> tuple[int, str, str]:
        stdout, stderr = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = CheckDocs.main(["--root", str(self.root), *args])
        return code, stdout.getvalue(), stderr.getvalue()

    def test_json_reports_sorted_structured_diagnostics_for_every_check(self):
        self.write("AGENTS.md", "\n".join(f"- line {i}" for i in range(CheckDocs.MAX_AGENTS_LINES + 1)) + "\n")
        self.write("CLAUDE.md", "# Drifted copy\n")
        self.write("docs/Guide.md", "# Guide\n")
        self.write(
            "README.md",
            "[anchor](docs/Guide.md#nope)\n"
            "[case](docs/guide.md)\n"
            "[out](../outside.md)\n"
            "[abs](C:/abs/path.md)\n"
            "C:\\Users\\alice\\x\n",
        )
        code, out, err = self.run_main("--json")
        self.assertEqual((code, err), (1, ""))
        report = json.loads(out)
        self.assertEqual(set(report), {"version", "checked_files", "diagnostics"})
        self.assertEqual((report["version"], report["checked_files"]), (1, 4))
        for item in report["diagnostics"]:
            self.assertEqual(set(item), {"path", "line", "code", "message"})
        self.assertEqual(
            [(d["path"], d["line"], d["code"]) for d in report["diagnostics"]],
            [
                ("AGENTS.md", 1, "entry-budget"),
                ("CLAUDE.md", 1, "entry-alias"),
                ("README.md", 1, "missing-anchor"),
                ("README.md", 2, "missing-link"),
                ("README.md", 3, "outside-link"),
                ("README.md", 4, "absolute-link"),
                ("README.md", 5, "local-path"),
            ],
        )
        errors, _ = CheckDocs.check_repo(self.root)
        self.assertEqual(sorted(errors), sorted(f"{d['path']}:{d['line']}: {d['message']}" for d in report["diagnostics"]))

    def test_json_success_is_empty_report(self):
        (self.root / "README.md").write_bytes(b"\xef\xbb\xbf# Title\n\n[self](#title)\n")
        code, out, err = self.run_main("--json")
        self.assertEqual((code, err), (0, ""))
        self.assertEqual(json.loads(out), {"version": 1, "checked_files": 1, "diagnostics": []})

    def test_invalid_utf8_is_read_error_in_both_modes(self):
        self.write("README.md", "[bad](docs/Bad.md#x)\n")
        (self.root / "docs").mkdir()
        (self.root / "docs" / "Bad.md").write_bytes(b"# ok\n\xff\n")
        code, out, err = self.run_main("--json")
        self.assertEqual((code, err), (1, ""))
        report = json.loads(out)
        self.assertEqual(report["checked_files"], 2)
        self.assertEqual([(d["path"], d["line"], d["code"]) for d in report["diagnostics"]], [("docs/Bad.md", 2, "read-error")])
        code, out, err = self.run_main()
        self.assertEqual((code, out), (1, ""))
        self.assertIn("docs/Bad.md:2:", err)

    def test_invalid_utf8_offset_counts_the_bom(self):
        (self.root / "README.md").write_bytes(b"\xef\xbb\xbf# ok\n\xff\n")
        code, out, err = self.run_main("--json")
        self.assertEqual((code, err), (1, ""))
        diagnostic = json.loads(out)["diagnostics"][0]
        self.assertEqual((diagnostic["line"], diagnostic["code"]), (2, "read-error"))
        self.assertIn("byte offset 8", diagnostic["message"])

    def test_source_line_links_require_existing_ordered_ranges(self):
        (self.root / "source.cpp").write_bytes(b"first\r\nsecond")
        self.write("empty.cpp", "")
        self.write(
            "README.md",
            "[first](source.cpp#L1)\n"
            "[last](source.cpp#L2)\n"
            "[range](source.cpp#L1-L2)\n"
            "[other fragment](source.cpp#symbol)\n"
            "[zero](source.cpp#L0)\n"
            "[missing](source.cpp#L3)\n"
            "[reversed](source.cpp#L2-L1)\n"
            "[past end](source.cpp#L1-L3)\n"
            f"[huge](source.cpp#L{'9' * 5000})\n"
            "[empty](empty.cpp#L1)\n",
        )
        code, out, err = self.run_main("--json")
        self.assertEqual((code, err), (1, ""))
        report = json.loads(out)
        self.assertEqual(report["checked_files"], 1)
        self.assertEqual(
            [(d["path"], d["line"], d["code"]) for d in report["diagnostics"]],
            [("README.md", line, "missing-anchor") for line in range(5, 11)],
        )

    def test_unreadable_source_line_target_is_reported_once(self):
        source = self.write("source.cpp", "first\nsecond\n")
        self.write("README.md", "[one](source.cpp#L1)\n[two](source.cpp#L2)\n")
        read_bytes = Path.read_bytes

        def read(path):
            if path == source:
                raise PermissionError("denied")
            return read_bytes(path)

        with mock.patch.object(Path, "read_bytes", autospec=True, side_effect=read):
            code, out, err = self.run_main("--json")
        self.assertEqual((code, err), (1, ""))
        self.assertEqual(
            [(d["path"], d["code"]) for d in json.loads(out)["diagnostics"]],
            [("source.cpp", "read-error")],
        )

    def test_resolved_source_link_cannot_leave_repository(self):
        source = self.write("source.cpp", "first\n")
        self.write("README.md", "[source](source.cpp#L1)\n")
        resolve = Path.resolve
        with mock.patch.object(Path, "resolve", autospec=True, side_effect=(
            lambda path, *args, **kwargs: self.root.parent / "outside.cpp"
            if path == source else resolve(path, *args, **kwargs)
        )):
            code, out, err = self.run_main("--json")
        self.assertEqual((code, err), (1, ""))
        self.assertEqual([d["code"] for d in json.loads(out)["diagnostics"]], ["outside-link"])

    def test_resolved_document_cannot_leave_repository(self):
        document = self.write("README.md", "# Test\n")
        resolve = Path.resolve
        with mock.patch.object(Path, "resolve", autospec=True, side_effect=(
            lambda path, *args, **kwargs: self.root.parent / "outside.md"
            if path == document else resolve(path, *args, **kwargs)
        )), mock.patch.object(Path, "read_bytes", side_effect=AssertionError("must not read outside")):
            code, out, err = self.run_main("--json")
        self.assertEqual((code, err), (1, ""))
        report = json.loads(out)
        self.assertEqual(report["checked_files"], 1)
        self.assertEqual(
            [(d["path"], d["line"], d["code"]) for d in report["diagnostics"]],
            [("README.md", 1, "outside-link")],
        )

    def test_inaccessible_directory_fails_instead_of_skipping_its_documents(self):
        self.write("README.md", "# Visible\n")
        hidden = self.write("docs/hidden/Guide.md", "# Hidden\n").parent
        scandir = CheckDocs.os.scandir

        def scan(path):
            if Path(path) == hidden:
                raise PermissionError(13, "denied", str(hidden))
            return scandir(path)

        with mock.patch.object(CheckDocs.os, "scandir", side_effect=scan):
            code, out, err = self.run_main("--json")
            text_code, _, text_err = self.run_main()
        self.assertEqual((code, err, text_code), (1, "", 1))
        self.assertEqual(
            [(d["path"], d["line"], d["code"]) for d in json.loads(out)["diagnostics"]],
            [("docs/hidden", 1, "read-error")],
        )
        self.assertIn("docs/hidden:1:", text_err)

    def test_document_resolution_failure_is_a_read_error(self):
        document = self.write("README.md", "# Test\n")
        resolve = Path.resolve

        for error in (OSError(13, "denied"), RuntimeError("symlink loop")):
            with self.subTest(error=type(error).__name__):
                def resolve_path(path, *args, **kwargs):
                    if path == document:
                        raise error
                    return resolve(path, *args, **kwargs)

                with mock.patch.object(Path, "resolve", autospec=True, side_effect=resolve_path):
                    code, out, err = self.run_main("--json")
                self.assertEqual((code, err), (1, ""))
                self.assertEqual(
                    [(d["path"], d["line"], d["code"]) for d in json.loads(out)["diagnostics"]],
                    [("README.md", 1, "read-error")],
                )

    def test_link_resolution_or_listing_failure_is_a_read_error(self):
        source = self.write("docs/source.cpp", "one\n")
        self.write("README.md", "[source](docs/source.cpp#L1)\n")
        resolve, listdir = Path.resolve, CheckDocs.os.listdir

        def resolve_path(path, *args, **kwargs):
            if path == source:
                raise OSError(13, "denied")
            return resolve(path, *args, **kwargs)

        def list_directory(path):
            if Path(path) == source.parent:
                raise PermissionError(13, "denied", str(source.parent))
            return listdir(path)

        for target, name, replacement in ((Path, "resolve", resolve_path),
                                          (CheckDocs.os, "listdir", list_directory)):
            with self.subTest(operation=name):
                with mock.patch.object(target, name, autospec=True, side_effect=replacement):
                    code, out, err = self.run_main("--json")
                self.assertEqual((code, err), (1, ""))
                self.assertEqual(
                    [(d["path"], d["line"], d["code"]) for d in json.loads(out)["diagnostics"]],
                    [("README.md", 1, "read-error")],
                )

    def test_missing_or_file_root_is_invalid_root(self):
        file_root = self.write("file.md", "# x\n")
        for root in (self.root / "missing", file_root):
            self.root = root
            code, out, err = self.run_main("--json")
            self.assertEqual((code, err), (1, ""))
            report = json.loads(out)
            self.assertEqual(report["checked_files"], 0)
            self.assertEqual([d["code"] for d in report["diagnostics"]], ["invalid-root"])
            code, out, err = self.run_main()
            self.assertEqual((code, out), (1, ""))
            self.assertIn("ERROR:", err)


if __name__ == "__main__":
    unittest.main()

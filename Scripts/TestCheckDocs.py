import tempfile
import unittest
from pathlib import Path

import CheckDocs


class CheckDocsTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def write(self, name: str, text: str) -> Path:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        return path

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


if __name__ == "__main__":
    unittest.main()

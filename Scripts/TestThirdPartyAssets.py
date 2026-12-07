import contextlib
import io
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import mock_open, patch

import ThirdPartyAssets as assets


class ThirdPartyGitTests(unittest.TestCase):
    def check_with(self, run):
        output = io.StringIO()
        with patch.object(assets, "load", return_value={"assets": []}), \
                patch.object(assets, "DOMAIN_MANIFESTS", {}), \
                patch("builtins.open", mock_open(read_data=f"/{assets.LOCAL}/\n")), \
                patch.object(assets.subprocess, "run", side_effect=run), \
                contextlib.redirect_stdout(output):
            accepted = assets.check()
        return accepted, output.getvalue()

    def test_failed_query_is_not_an_empty_listing(self):
        result = subprocess.CompletedProcess(["git", "ls-files"], 128, "", "query failed")
        with patch.object(assets.subprocess, "run", return_value=result):
            with self.assertRaises(subprocess.CalledProcessError):
                assets.git("ls-files", assets.LOCAL)

    def test_successful_empty_queries_are_accepted(self):
        def run(command, **kwargs):
            return subprocess.CompletedProcess(command, 0, '{"files": null}' if command[1] == "lfs" else "", "")

        accepted, output = self.check_with(run)
        self.assertTrue(accepted)
        self.assertIn("0 problems", output)

    def test_each_failed_query_rejects_check(self):
        for failed in ("ls-files", "diff", "lfs"):
            with self.subTest(query=failed):
                def run(command, **kwargs):
                    return subprocess.CompletedProcess(
                        command, 128 if command[1] == failed else 0,
                        '{"files": null}' if command[1] == "lfs" else "", "query failed")

                accepted, output = self.check_with(run)
                self.assertFalse(accepted)
                self.assertIn("PROBLEM", output)
                self.assertIn(failed, output)
                self.assertIn("query failed", output)
                self.assertIn("1 problems", output)

    def test_missing_git_rejects_check(self):
        def run(command, **kwargs):
            raise FileNotFoundError("git executable missing")

        accepted, output = self.check_with(run)
        self.assertFalse(accepted)
        self.assertIn("git executable missing", output)
        self.assertIn("3 problems", output)

    def test_restricted_results_still_reject_check(self):
        for found in ("ls-files", "diff", "lfs"):
            with self.subTest(query=found):
                def run(command, **kwargs):
                    path = f"{assets.LOCAL}/Pack/Asset.uasset"
                    if command[1] == "lfs":
                        text = json.dumps({"files": [{"name": path}] if found == "lfs" else None})
                    else:
                        text = path + "\0" if command[1] == found else ""
                    return subprocess.CompletedProcess(command, 0, text, "")

                accepted, output = self.check_with(run)
                self.assertFalse(accepted)
                self.assertIn("restricted content", output)
                self.assertIn("1 problems", output)

    def test_git_nul_output_preserves_newlines_in_paths(self):
        path = f"{assets.LOCAL}/Pack/line\nbreak.uasset"
        result = subprocess.CompletedProcess(["git", "ls-files"], 0, path + "\0", "")
        with patch.object(assets.subprocess, "run", return_value=result):
            self.assertEqual(assets.git("ls-files", "-z", "--", assets.LOCAL), [path])

    def test_unterminated_git_path_listing_fails_closed(self):
        def run(command, **kwargs):
            output = f"{assets.LOCAL}/Pack" if command[1] == "ls-files" else ""
            if command[1] == "lfs":
                output = '{"files": null}'
            return subprocess.CompletedProcess(command, 0, output, "")

        accepted, output = self.check_with(run)
        self.assertFalse(accepted)
        self.assertIn("unterminated", output)

    @unittest.skipUnless(shutil.which("git"), "Git is required")
    def test_actual_git_quoted_unicode_paths_are_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)

            def git(*args):
                return subprocess.run(["git", "-C", temp, *args], check=True, capture_output=True,
                                      text=True, encoding="utf-8").stdout

            git("init", "-q")
            git("config", "core.quotePath", "true")
            path = root / assets.LOCAL / "中文素材.uasset"
            path.parent.mkdir(parents=True)
            path.write_bytes(b"fixture")
            (root / ".gitignore").write_text(f"/{assets.LOCAL}/\n", encoding="utf-8")
            git("add", "-f", "--", path.relative_to(root).as_posix())
            self.assertTrue(git("ls-files", "--", assets.LOCAL).startswith('"'))
            real_git = assets.git

            def listing(*args):
                return ['{"files": null}'] if args[0] == "lfs" else real_git(*args)

            output = io.StringIO()
            with patch.object(assets, "ROOT", temp), patch.object(assets, "load", return_value={"assets": []}), \
                    patch.object(assets, "DOMAIN_MANIFESTS", {}), patch.object(assets, "git", side_effect=listing), \
                    contextlib.redirect_stdout(output):
                self.assertFalse(assets.check())
            self.assertIn("restricted content", output.getvalue())

    def test_lfs_json_paths_and_malformed_listing_fail_closed(self):
        path = f"{assets.LOCAL}/Pack/line\nbreak.uasset"
        for output in (json.dumps({"files": [{"name": path}]}), '{"files": [null]}'):
            with self.subTest(output=output):
                def run(command, **kwargs):
                    return subprocess.CompletedProcess(command, 0, output if command[1] == "lfs" else "", "")

                accepted, report = self.check_with(run)
                self.assertFalse(accepted, report)
                self.assertIn("PROBLEM", report)


class ThirdPartyManifestTests(unittest.TestCase):
    domain = "SourceData/Audio/audio_cues.json"

    def asset(self, name="pack", link=True, storage="tracked"):
        asset = {"id": name, "storage": storage, "rights": dict.fromkeys(assets.RIGHTS, "yes")}
        if link:
            asset["domain_manifest"] = f"{self.domain}#packs/{name}"
        return asset

    def check_with(self, entries, domain_data):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            manifest = root / "assets.json"
            manifest.write_text(json.dumps({"assets": entries}), encoding="utf-8")
            domain = root / self.domain
            domain.parent.mkdir(parents=True)
            if domain_data is not None:
                domain.write_text(json.dumps(domain_data), encoding="utf-8")
            (root / ".gitignore").write_text(f"/{assets.LOCAL}/\n", encoding="utf-8")
            output = io.StringIO()
            with patch.object(assets, "ROOT", str(root)), \
                    patch.object(assets, "MANIFEST", str(manifest)), \
                    patch.object(assets, "DOMAIN_MANIFESTS", {self.domain: "audio"}), \
                    patch.object(assets, "git", side_effect=lambda *args: ['{"files": null}'] if args[0] == "lfs" else []), \
                    contextlib.redirect_stdout(output):
                accepted = assets.check()
            return accepted, output.getvalue()

    def test_domain_links_are_valid_and_standalone_records_are_allowed(self):
        entries = [self.asset(), self.asset("standalone", link=False)]
        domain = {"packs": [{"id": "pack", "license": "CC0"},
                            {"id": "owned", "license": "Project-owned"}]}
        accepted, output = self.check_with(entries, domain)
        self.assertTrue(accepted, output)

    def test_domain_links_must_resolve_to_the_same_pack(self):
        domain = {"packs": [{"id": "pack", "license": "CC0"}]}
        for reference in (f"{self.domain}#packs/other", "SourceData/Audio/missing.json#packs/pack", "", 7):
            with self.subTest(reference=reference):
                entry = self.asset()
                entry["domain_manifest"] = reference
                accepted, output = self.check_with([entry], domain)
                self.assertFalse(accepted, output)
                self.assertIn("domain_manifest", output)
        accepted, output = self.check_with([self.asset()], {"packs": []})
        self.assertFalse(accepted, output)
        self.assertIn("domain_manifest", output)

    def test_each_third_party_domain_pack_requires_a_backlink(self):
        accepted, output = self.check_with([self.asset(link=False)],
                                           {"packs": [{"id": "pack", "license": "CC0"}]})
        self.assertFalse(accepted, output)
        self.assertIn("domain_manifest", output)

    def test_missing_or_malformed_domain_pack_list_fails_explicitly(self):
        for domain in (None, {}, {"packs": {}}):
            with self.subTest(domain=domain):
                accepted, output = self.check_with([], domain)
                self.assertFalse(accepted, output)
                self.assertIn("PROBLEM", output)

    def test_domain_pack_ids_are_unique(self):
        domain = {"packs": [{"id": "pack", "license": "CC0"}, {"id": "pack", "license": "CC0"}]}
        accepted, output = self.check_with([self.asset()], domain)
        self.assertFalse(accepted, output)
        self.assertIn("duplicate", output)

    def test_local_only_paths_cannot_escape_the_restricted_directory(self):
        for field in ("original_path", "adapted_paths"):
            with self.subTest(field=field):
                entry = self.asset(link=False, storage="local-only")
                path = "Content/ThirdParty/Fab/../../Public/Pack"
                entry[field] = [path] if field == "adapted_paths" else path
                accepted, output = self.check_with([entry], {"packs": []})
                self.assertFalse(accepted, output)
                self.assertIn("local-only", output)
        entry = self.asset(link=False, storage="local-only")
        entry["original_path"] = "Content\\ThirdParty\\Fab\\Pack"
        accepted, output = self.check_with([entry], {"packs": []})
        self.assertTrue(accepted, output)

    def test_windows_drive_and_colon_segments_are_rejected(self):
        for path in ("Content/ThirdParty/Fab/D:/Public/Pack",
                     "Content/ThirdParty/Fab/C:relative/Pack",
                     "Content\\ThirdParty\\Fab\\Pack:stream",
                     "Content/ThirdParty/Fab/D:/../Pack"):
            for field in ("original_path", "adapted_paths"):
                with self.subTest(path=path, field=field):
                    entry = self.asset(link=False, storage="local-only")
                    entry[field] = [path] if field == "adapted_paths" else path
                    accepted, output = self.check_with([entry], {"packs": []})
                    self.assertFalse(accepted, output)
                    self.assertIn("local-only", output)

    def test_invalid_adapted_path_shapes_do_not_become_empty_lists(self):
        for value in ("", False, {}):
            with self.subTest(value=value):
                entry = self.asset(link=False)
                entry["adapted_paths"] = value
                accepted, output = self.check_with([entry], {"packs": []})
                self.assertFalse(accepted, output)
                self.assertIn("adapted_paths", output)

    def test_link_rejects_escaping_paths_before_creating_a_store(self):
        for path in ("Content/ThirdParty/Fab/../../Public/Pack", "Content/ThirdParty/Fab/D:/Public/Pack",
                     "Content/ThirdParty/Fab/C:relative/Pack", False):
            with self.subTest(path=path):
                entry = self.asset(link=False, storage="local-only")
                entry["original_path"] = path
                output = io.StringIO()
                with patch.object(assets, "load", return_value={"assets": [entry]}), \
                        patch.dict(os.environ, {"LD_THIRDPARTY_ROOT": "local-store"}), \
                        patch.object(assets.os, "makedirs") as mkdir, \
                        patch.object(assets.os.path, "exists", return_value=True), \
                        patch.object(assets.os.path, "isdir", return_value=False), \
                        patch.object(assets.subprocess, "run") as run, \
                        contextlib.redirect_stdout(output):
                    self.assertFalse(assets.link())
                mkdir.assert_not_called()
                run.assert_not_called()
                self.assertIn("PROBLEM", output.getvalue())

    def test_link_resolves_backslash_paths_consistently(self):
        entry = self.asset(link=False, storage="local-only")
        entry["original_path"] = "Content\\ThirdParty\\Fab\\Pack"
        output = io.StringIO()
        with tempfile.TemporaryDirectory() as temp:
            expected = Path(temp) / "Content" / "ThirdParty" / "Fab" / "Pack"
            with patch.object(assets, "ROOT", temp), \
                    patch.object(assets, "load", return_value={"assets": [entry]}), \
                    patch.dict(os.environ, {"LD_THIRDPARTY_ROOT": "local-store"}), \
                    patch.object(assets.os, "makedirs"), \
                    patch.object(assets.os.path, "exists", return_value=True), \
                    patch.object(assets.os.path, "isdir", side_effect=lambda path: Path(path) == expected), \
                    contextlib.redirect_stdout(output):
                self.assertTrue(assets.link(), output.getvalue())


if __name__ == "__main__":
    unittest.main()

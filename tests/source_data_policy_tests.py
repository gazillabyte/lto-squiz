# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
import importlib.util
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("source_policy", ROOT / "scripts/check-source-data.py")
policy = importlib.util.module_from_spec(spec)
spec.loader.exec_module(policy)


class SourcePolicyTests(unittest.TestCase):
    def test_private_names_and_capture_formats(self):
        for name in ["mptapes.md", "notes/new-vendor.md", "vendor-relationships/terms.txt",
                     "private/message.txt", "invitations/mptapes.md", "invitations/contact.txt",
                     "docs/invitations/contact.csv", "INVITATIONS/contact.txt",
                     "REPORT.MD", "sample.ltocm", "sample.json", "sample.squiz", "docs/wiki/private-vendor.md",
                     "lto-squiz.yaml", "settings/private.yml", ".github/workflows/private/config.yml", "cm-reports/tape.txt"]:
            with self.subTest(name=name):
                self.assertTrue(policy.forbidden_name(name))

    def test_explicit_public_files(self):
        for name in ["README.md", "SECURITY.md", "vcpkg.json", "src/tray.cpp", "docs/images/lto-squiz.png",
                     "docs/images/acr122u-reader-example.png", "docs/wiki/Home.md", "libsquiz/README.md", "cm-application-data.md",
                     "docs/wiki/Bug-Reports-and-Enhancements.md", ".github/workflows/build.yml",
                     ".github/dependabot.yml", ".github/ISSUE_TEMPLATE/bug-report.yml",
                     ".github/ISSUE_TEMPLATE/config.yml", ".github/ISSUE_TEMPLATE/enhancement.yml"]:
            self.assertFalse(policy.forbidden_name(name))

    def test_email_content_in_public_document(self):
        for data in [b"# Notes\nFrom: example@example.invalid\n",
                     b"# Notes\n> Subject: Synthetic correspondence\n",
                     b"Private local project reference\n"]:
            self.assertTrue(policy.forbidden_content("README.md", data))
        self.assertFalse(policy.forbidden_content("README.md", b"# Product documentation\n"))

    def test_unapproved_binary(self):
        self.assertFalse(policy.forbidden_content("assets/manufacturers/fujifilm.ico", b"ICO\0data"))
        self.assertTrue(policy.forbidden_content("assets/manufacturers/unapproved.ico", b"ICO\0data"))
        self.assertTrue(policy.forbidden_content("notes/image.png", b"PNG\0data"))
        self.assertFalse(policy.forbidden_content("assets/LTO-Squiz.png", b"PNG\0data"))

    def test_staged_blob_and_entire_push_history(self):
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="source-policy-", dir=build) as directory:
            repo = Path(directory).resolve()
            self.assertTrue(repo.is_relative_to(build.resolve()))

            def git(*args):
                return subprocess.check_output(["git", *args], cwd=repo, stderr=subprocess.STDOUT, text=True).strip()

            def commit(message):
                git("-c", "user.name=Policy Test", "-c", "user.email=test@example.invalid",
                    "-c", "core.hooksPath=disabled-hooks", "commit", "-qm", message)
                return git("rev-parse", "HEAD")

            git("init", "-q")
            (repo / "README.md").write_text("# Synthetic product\n", encoding="utf-8")
            git("add", ".")
            public = commit("Public baseline")
            with patch.object(policy, "ROOT", repo), patch("sys.stdout", new=io.StringIO()):
                self.assertEqual(policy.check(), 0)
                (repo / "README.md").write_text("From: example@example.invalid\n", encoding="utf-8")
                git("add", "README.md")
                (repo / "README.md").write_text("# Clean unstaged replacement\n", encoding="utf-8")
                self.assertEqual(policy.check(), 1, "Must inspect staged content")
                git("reset", "--hard", public)
                (repo / "invitations").mkdir()
                (repo / "invitations/private-note.txt").write_text("Synthetic private note\n", encoding="utf-8")
                git("add", ".")
                commit("Private ancestor")
                git("rm", "-q", "invitations/private-note.txt")
                tip = commit("Remove private note")
                self.assertEqual(policy.check(tip), 0)
                hook_input = f"refs/heads/main {tip} refs/heads/main {public}\n"
                with patch.object(sys, "argv", ["check-source-data.py", "--check-push"]), \
                     patch("sys.stdin", io.StringIO(hook_input)):
                    self.assertEqual(policy.main(), 1, "Deleted private ancestor must still block a push")


if __name__ == "__main__":
    unittest.main()

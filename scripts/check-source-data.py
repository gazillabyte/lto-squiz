# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
"""Reject private documents and captured data before commit/push and in CI."""
from pathlib import Path, PurePosixPath
import argparse
import io
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
JSON_CONFIGS = {
    "CMakePresets.json",
    "vcpkg.json",
    "third_party/lto-cm-analyzer/upstream.json",
    "third_party/lto-cm-analyzer-errolt/upstream.json",
}
PUBLIC_YAML_CONFIGS = {
    ".github/dependabot.yml", ".github/ISSUE_TEMPLATE/bug-report.yml",
    ".github/ISSUE_TEMPLATE/config.yml", ".github/ISSUE_TEMPLATE/enhancement.yml",
}
DATA_SUFFIXES = {".squiz", ".bin", ".eml", ".ltocm", ".dump", ".raw", ".hex", ".log"}
LOCAL_DIRS = {
    "build", "dist", "tmp", ".tools", "scans", "captures",
    "test-scans", "scan-data", "reports", "cm-reports", "private",
    "vendor-relationships", "vendor-correspondence", "invitations",
}
PUBLIC_MARKDOWN = {
    "README.md", "CHANGELOG.md", "SECURITY.md", "callback.md", "cli.md", "decoder.md", "development.md",
    "cm-application-data.md", "libsquiz/README.md", "endpoint-license.md", "reader-dll-framework.md", "veritape-reader.md",
    "docs/references/README.md", "templates/callback/README.md",
    "third_party/README.md", "third_party/lto-cm-analyzer/README.md",
    "third_party/lto-cm-analyzer-errolt/README.md",
    "docs/wiki/Desktop-Client.md", "docs/wiki/CLI-Client.md", "docs/wiki/Squiz-CM-Updates.md", "docs/wiki/Home.md", "docs/wiki/Getting-Started.md",
    "docs/wiki/Readers-and-Setup.md", "docs/wiki/Scanning-and-Viewing-Results.md",
    "docs/wiki/Reports-and-JSON.md", "docs/wiki/Connection-Settings-and-Uploads.md",
    "docs/wiki/Callback-Integrations.md", "docs/wiki/Troubleshooting.md",
    "docs/wiki/Privacy-and-Security.md", "docs/wiki/Bug-Reports-and-Enhancements.md",
    "docs/wiki/_Sidebar.md", "docs/wiki/_Footer.md",
}
APPROVED_IMAGES = {  # Explicitly supplied/approved for README publication.
    "docs/images/lto-squiz.png",
    "docs/images/acr122u-reader-example.png",
}
# Manufacturer artwork explicitly supplied for UI use. No wildcard binary allowance.
MANUFACTURER_ICONS = {
    "assets/manufacturers/adic.ico",
    "assets/manufacturers/certance.ico",
    "assets/manufacturers/dell.ico",
    "assets/manufacturers/emtec.ico",
    "assets/manufacturers/exabyte.ico",
    "assets/manufacturers/fujifilm.ico",
    "assets/manufacturers/fujitsu.ico",
    "assets/manufacturers/hp.ico",
    "assets/manufacturers/hpe.ico",
    "assets/manufacturers/ibm.ico",
    "assets/manufacturers/imation.ico",
    "assets/manufacturers/lenovo.ico",
    "assets/manufacturers/maxell.ico",
    "assets/manufacturers/nec.ico",
    "assets/manufacturers/oracle.ico",
    "assets/manufacturers/overland.ico",
    "assets/manufacturers/quantegy.ico",
    "assets/manufacturers/quantum.ico",
    "assets/manufacturers/rps.ico",
    "assets/manufacturers/seagate.ico",
    "assets/manufacturers/sony.ico",
    "assets/manufacturers/spectra.ico",
    "assets/manufacturers/stk.ico",
    "assets/manufacturers/storagetek.ico",
    "assets/manufacturers/sun.ico",
    "assets/manufacturers/tandberg.ico",
    "assets/manufacturers/tandberg_storage.ico",
    "assets/manufacturers/tdk.ico",
    "assets/manufacturers/unknown.ico",
    "assets/manufacturers/verbatim.ico",
}
ASSETS = {"assets/LTFS-badge.bmp", "assets/LTO-Squiz.ico", "assets/LTO-Squiz.png"} | APPROVED_IMAGES | MANUFACTURER_ICONS


def forbidden_name(name):
    path = PurePosixPath(name)
    return (
        bool({part.lower() for part in path.parts} & LOCAL_DIRS)
        or name.lower() in {"handover.md", "mptapes.md"}
        or (path.suffix.lower() == ".md" and name not in PUBLIC_MARKDOWN)
        or (name.startswith("docs/images/") and name not in APPROVED_IMAGES)
        or name.startswith("docs/references/local/")
        or path.suffix.lower() in DATA_SUFFIXES
        or (path.suffix.lower() == ".json" and name not in JSON_CONFIGS)
        or (path.suffix.lower() in {".yaml", ".yml"} and name not in PUBLIC_YAML_CONFIGS and not (name.startswith(".github/workflows/") and len(path.parts) == 3))
    )


def forbidden_content(name, data):
    if b"\0" in data[:8192] and name not in ASSETS:
        return True
    if PurePosixPath(name).suffix.lower() == ".md":
        text = data.decode("utf-8", errors="replace")
        if re.search(r"(?im)^\s*(?:>\s*)?(?:From|To|Subject|Date):\s+", text):
            return True
        if re.search(r"private (?:local (?:project )?reference|correspondence|vendor correspondence)", text[:512], re.I):
            return True
    return False


def check(revision=None):
    command = (["git", "ls-tree", "-r", "-z", revision] if revision
               else ["git", "ls-files", "--stage", "-z"])
    entries = []
    for row in subprocess.check_output(command, cwd=ROOT).split(b"\0"):
        if not row:
            continue
        meta, name = row.split(b"\t", 1)
        mode, middle, last = meta.decode("ascii").split()
        if revision:
            oid = last
        else:
            oid = middle
            if last != "0":
                raise RuntimeError("Resolve merge conflicts before checking source data")
        entries.append((name.decode("utf-8"), mode, oid))
    # One batch avoids a Git process per file; inspect stored blobs, not worktree data.
    ids = list(dict.fromkeys(oid for _, _, oid in entries))
    output = subprocess.check_output(
        ["git", "cat-file", "--batch"], cwd=ROOT,
        input=("\n".join(ids) + ("\n" if ids else "")).encode("ascii"),
    )
    stream = io.BytesIO(output)
    blobs = {}
    for oid in ids:
        actual, kind, size = stream.readline().decode("ascii").split()
        if actual != oid or kind != "blob":
            raise RuntimeError("Unexpected Git object in source tree")
        blobs[oid] = stream.read(int(size))
        if stream.read(1) != b"\n":
            raise RuntimeError("Invalid Git blob framing")
    rejected = [name for name, mode, oid in entries
                if mode not in {"100644", "100755"}
                or forbidden_name(name) or forbidden_content(name, blobs[oid])]
    if rejected:
        print("Private vendor notes, scan/report files or unexpected data must not be committed/pushed:")
        print("\n".join(rejected))
        return 1
    print(f"Source-data policy passed for {len(entries)} files ({revision or 'index'}).")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--revision", help="Check a committed tree instead of the index")
    group.add_argument("--check-push", action="store_true", help="Read pre-push refs on stdin and check their complete commit history")
    args = parser.parse_args()
    if not args.check_push:
        return check(args.revision)
    revisions = set()
    for line in sys.stdin:
        fields = line.split()
        if len(fields) != 4:
            raise RuntimeError("Invalid Git pre-push input")
        local_ref, local_oid, remote_ref, remote_oid = fields
        if set(local_oid) == {"0"}:  # Branch/tag deletion has no content to inspect.
            continue
        if not re.fullmatch(r"[0-9a-fA-F]{40,64}", local_oid):
            raise RuntimeError("Invalid Git object ID")
        revisions.update(subprocess.check_output(
            ["git", "rev-list", local_oid], cwd=ROOT, text=True).splitlines())
    return max((check(revision) for revision in sorted(revisions)), default=0)


if __name__ == "__main__":
    sys.exit(main())

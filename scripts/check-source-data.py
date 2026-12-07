# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
"""Reject captured-data files in the Git index (also run by CI)."""
from pathlib import Path, PurePosixPath
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
JSON_CONFIGS = {
    "CMakePresets.json",
    "vcpkg.json",
    "third_party/lto-cm-analyzer/upstream.json",
    "third_party/lto-cm-analyzer-errolt/upstream.json",
}
DATA_SUFFIXES = {".bin", ".eml", ".dump", ".raw", ".hex", ".log"}
LOCAL_DIRS = {
    "build", "dist", "tmp", ".tools", "scans", "captures",
    "test-scans", "scan-data", "reports",
}
APPROVED_IMAGES = {  # Explicitly supplied/approved for README publication.
    "docs/images/lto-squiz.png",
    "docs/images/acr122u-reader-example.png",
}
ASSETS = {"assets/LTFS-badge.bmp", "assets/LTO-Squiz.ico", "assets/LTO-Squiz.png"} | APPROVED_IMAGES


def main():
    names = subprocess.check_output(
        ["git", "ls-files", "--cached", "-z"], cwd=ROOT
    ).decode("utf-8").split("\0")
    rejected = []
    checked = 0
    for name in filter(None, names):
        path = PurePosixPath(name)
        lowered = {part.lower() for part in path.parts}
        forbidden = (
            bool(lowered & LOCAL_DIRS)
            or name == "handover.md"
            or (name.startswith("docs/images/") and name not in APPROVED_IMAGES)
            or name.startswith("docs/references/local/")
            or path.suffix.lower() in DATA_SUFFIXES
            or (path.suffix.lower() == ".json" and name not in JSON_CONFIGS)
        )
        # Read the staged blob rather than an unstaged working-tree replacement.
        data = subprocess.check_output(["git", "show", f":{name}"], cwd=ROOT)
        if b"\0" in data[:8192] and name not in ASSETS:
            forbidden = True
        if forbidden:
            rejected.append(name)
        checked += 1
    if rejected:
        print("Local scan/report or unexpected binary files must not be committed:")
        print("\n".join(rejected))
        return 1
    print(f"Source-data policy passed for {checked} indexed files.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

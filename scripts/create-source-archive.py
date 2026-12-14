# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
"""Create a policy-checked source preview from public tracked/unignored files."""
import argparse
import importlib.util
import json
from pathlib import Path
import subprocess
import tarfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--output", type=Path, default=root / "dist")
args = parser.parse_args()
version = json.loads((root / "vcpkg.json").read_text())["version-semver"]
if not version or any(c not in "0123456789." for c in version):
    raise SystemExit("Invalid source version")
spec = importlib.util.spec_from_file_location("source_policy", root / "scripts/check-source-data.py")
policy = importlib.util.module_from_spec(spec)
spec.loader.exec_module(policy)
names = subprocess.check_output(
    ["git", "ls-files", "--cached", "--others", "--exclude-standard", "-z"], cwd=root
).decode("utf-8").split("\0")
files = []
for name in sorted(set(filter(None, names))):
    path = root / name
    if not path.exists():  # Removed files from the decoder extraction.
        continue
    if path.is_symlink() or not path.is_file() or not path.resolve().is_relative_to(root):
        raise SystemExit("Unexpected source path: " + name)
    if policy.forbidden_name(name) or policy.forbidden_content(name, path.read_bytes()):
        raise SystemExit("Source-data policy rejected: " + name)
    files.append((name, path))
args.output.mkdir(parents=True, exist_ok=True)
archive = args.output / f"lto-squiz-{version}.tar.gz"
with tarfile.open(archive, "w:gz") as output:
    for name, path in files:
        info = output.gettarinfo(str(path), arcname=f"lto-squiz-{version}/{name}")
        info.uid = info.gid = 0
        info.uname = info.gname = "root"
        with path.open("rb") as source:
            output.addfile(info, source)
print(f"Created {archive} ({len(files)} policy-checked public source files).")
print("Local preview includes uncommitted changes; publish a matching upstream release before formal review.")

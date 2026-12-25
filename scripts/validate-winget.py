# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
"""Validate generated WinGet manifests, archive hash and nested executables."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import urllib.request
import zipfile

import jsonschema
import yaml

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("manifest_directory", type=Path)
parser.add_argument("archive", type=Path)
parser.add_argument("--schemas-dir", type=Path, default=Path("build/winget-schemas"))
args = parser.parse_args()
schema_names = {"installer": "installer", "defaultLocale": "defaultLocale", "version": "version"}
documents = {}
for path in sorted(args.manifest_directory.glob("*.yaml")):
    document = yaml.safe_load(path.read_text(encoding="utf-8-sig"))
    kind = document["ManifestType"]
    if kind not in schema_names or kind in documents:
        raise SystemExit("Unexpected or duplicate manifest type: " + kind)
    filename = f"manifest.{schema_names[kind]}.1.28.0.json"
    args.schemas_dir.mkdir(parents=True, exist_ok=True)
    schema_path = args.schemas_dir / filename
    if not schema_path.exists():
        url = "https://raw.githubusercontent.com/microsoft/winget-cli/master/schemas/JSON/manifests/v1.28.0/" + filename
        with urllib.request.urlopen(url, timeout=30) as response:
            schema_path.write_bytes(response.read())
    jsonschema.validate(document, json.loads(schema_path.read_text(encoding="utf-8-sig")))
    documents[kind] = document
if documents.keys() != schema_names.keys():
    raise SystemExit("Expected installer, defaultLocale and version manifests")
identities = {(d["PackageIdentifier"], d["PackageVersion"]) for d in documents.values()}
if len(identities) != 1:
    raise SystemExit("Manifest identities/versions disagree")
if documents["defaultLocale"].get("PackageUrl") != "https://github.com/gazillabyte/lto-squiz":
    raise SystemExit("Expected the public GitHub repository as the WinGet package URL")
installer = documents["installer"]
if installer["PackageIdentifier"] != "GazillaByte.LTOSquiz.CLI" or installer.get("Commands") != ["lto-squiz-cli"]:
    raise SystemExit("Expected only the LTO Squiz CLI package and command")
if installer.get("NestedInstallerFiles") != [{"RelativeFilePath": "lto-squiz-cli.exe", "PortableCommandAlias": "lto-squiz-cli"}]:
    raise SystemExit("Expected one CLI executable")
if args.archive.name != f"lto-squiz-cli-{installer['PackageVersion']}-x64.zip":
    raise SystemExit("Expected the CLI-only release ZIP")
digest = hashlib.sha256(args.archive.read_bytes()).hexdigest()
if len(installer["Installers"]) != 1 or installer["Installers"][0]["InstallerSha256"].lower() != digest:
    raise SystemExit("Installer SHA-256 does not match the portable archive")
if not installer["Installers"][0]["InstallerUrl"].endswith("/" + args.archive.name):
    raise SystemExit("Installer URL does not reference the generated archive")
with zipfile.ZipFile(args.archive) as archive:
    entries = {name.replace("\\", "/") for name in archive.namelist()}
    if len(entries) != len(archive.namelist()) or "LICENSE" not in entries or any(
        not re.fullmatch(r"lto-squiz-cli\.exe|squiz_rust\.dll|LICENSE|licenses/[\w.-]+\.txt", name) for name in entries
    ):
        raise SystemExit("CLI archive must contain only the CLI executable, its optional Rust runtime and license files")
for nested in installer["NestedInstallerFiles"]:
    if nested["RelativeFilePath"] not in entries:
        raise SystemExit("Missing nested executable: " + nested["RelativeFilePath"])
print("WinGet schemas, identities, SHA-256 and nested executable paths validated.")

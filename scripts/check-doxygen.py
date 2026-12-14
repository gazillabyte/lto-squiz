# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
"""Check file-level Doxygen contracts without scanning generated/vendor files."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
files = sorted(path for directory in ("src", "include", "libsquiz", "tests", "templates")
               for path in (root / directory).rglob("*")
               if path.suffix in (".cpp", ".h", ".hpp"))
missing = []
for path in files:
    source = path.read_text(encoding="utf-8")
    contracts = re.findall(r"/\*\*.*?\*/", source, re.S)
    if not any("@file" in text and "@brief" in text and "@details" in text
               and len(text) > 200 for text in contracts):
        missing.append(str(path.relative_to(root)))
if missing:
    raise SystemExit("Missing Doxygen file contracts:\n" + "\n".join(missing))
print(f"Doxygen file contracts verified for {len(files)} project-owned C++ files.")

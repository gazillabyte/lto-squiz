"""Create a searchable, page-preserving Markdown reference from the local SNIA PDF.

Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
The input document and generated transcription retain SNIA's separate copyright.
Requires pdfplumber from the bundled document runtime.
"""
from pathlib import Path
import hashlib
import json
import pdfplumber

root = Path(__file__).resolve().parents[1]
directory = root / "docs" / "references" / "local"
source = directory / "SNIA-LTFS-Format-2-5-1-Standard.pdf"
destination = source.with_suffix(".md")
url = "https://www.snia.org/sites/default/files/technical-work/ltfs/release/SNIA-LTFS-Format-2-5-1-Standard.pdf"
digest = hashlib.sha256(source.read_bytes()).hexdigest()
sections = [
    "# SNIA LTFS Format Specification 2.5.1",
    "Copyright (c) 2020 SNIA. All rights reserved. Credit to SNIA for granting permission for personal/internal reuse under the original usage notice, reproduced on PDF page 2. This document is not covered by the LTO Squiz MIT license.",
    f"Source: [SNIA specification]({url}) · [Original local PDF]({source.name})",
    f"PDF SHA-256: `{digest}`",
    "This is a complete page-by-page text transcription for local reference. Aligned text blocks retain table columns, examples, headers, and footers. Graphics and typographic meaning must be checked in the original PDF. No technical wording has intentionally been changed.",
]
stats = []
with pdfplumber.open(source) as pdf:
    sections.append(f"Pages: {len(pdf.pages)}\n\n## Page index\n\n" + " · ".join(f"[{n}](#pdf-page-{n})" for n in range(1,len(pdf.pages)+1)))
    for number, page in enumerate(pdf.pages, 1):
        text = page.extract_text(layout=True, x_density=7.25, y_density=13) or ""
        # Strip only unused outer whitespace; preserve the extracted wording and columns.
        text = text.strip("\n")
        fence = "`" * max(3, max((len(part) for part in __import__('re').findall(r'`+', text)), default=0)+1)
        sections.extend([f"## PDF page {number}",f"[View original page]({source.name}#page={number})",f"{fence}text\n{text}\n{fence}"])
        stats.append({"page": number, "characters": len(text), "source_characters": len(page.chars)})
destination.write_text("\n\n".join(sections)+"\n",encoding="utf-8")
(directory / "conversion-check.json").write_text(json.dumps({"source_sha256":digest,"pages":stats},indent=2)+"\n",encoding="utf-8")
print(json.dumps({"pages":len(stats),"empty_pages":[p['page'] for p in stats if p['characters']==0],"markdown_bytes":destination.stat().st_size,"sha256":digest}))

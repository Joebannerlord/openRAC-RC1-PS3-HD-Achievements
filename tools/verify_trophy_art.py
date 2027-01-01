"""Reject incomplete or mismatched locally staged trophy artwork."""
import json
import sys
from pathlib import Path

ui = Path(sys.argv[1])
ids = {t["id"] for t in json.loads((ui / "catalog.json").read_text(encoding="utf-8"))["trophies"]}
icons = ui / "icons"
index = json.loads((icons / "index.json").read_text(encoding="utf-8"))
indexed = set(index)
files = {p.stem for p in icons.glob("*.png")}
if len(index) != len(indexed) or ids != indexed or indexed != files:
    raise SystemExit(f"Artwork mismatch: missing={sorted(ids-files)}, extra={sorted(files-ids)}, index mismatch={sorted(ids ^ indexed)}")
for trophy in ids:
    if (icons / (trophy + ".png")).read_bytes()[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit(f"Invalid PNG: {trophy}")
print(f"Verified {len(ids)} trophy icons")

"""Restore the India MBTiles archive from Git LFS parts."""
import hashlib
import json
from pathlib import Path

root = Path(__file__).resolve().parent
parts_dir = root / "maps"
manifest = json.loads((parts_dir / "manifest.json").read_text(encoding="utf-8"))
destination = root / "runtime" / manifest["name"]
destination.parent.mkdir(parents=True, exist_ok=True)
if destination.exists():
    raise SystemExit(f"Destination already exists: {destination}")
temporary = destination.with_suffix(destination.suffix + ".partial")
digest = hashlib.sha256()
try:
    with temporary.open("xb") as output:
        for part in manifest["parts"]:
            with (parts_dir / part).open("rb") as source:
                while block := source.read(8 * 1024 * 1024):
                    output.write(block)
                    digest.update(block)
    if temporary.stat().st_size != manifest["size"] or digest.hexdigest() != manifest["sha256"]:
        raise ValueError("Map size or SHA-256 does not match the manifest. Run git lfs pull first.")
    temporary.rename(destination)
except Exception:
    if temporary.exists():
        temporary.unlink()
    raise
print(f"Restored {destination}")

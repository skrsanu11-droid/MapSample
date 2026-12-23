"""Restore the bundled India zoom 0–14 MBTiles file from Git LFS parts."""
import hashlib
import json
from pathlib import Path

root = Path(__file__).resolve().parent
parts = root / 'maps'
manifest = json.loads((parts / 'manifest.json').read_text(encoding='utf-8'))
destination = root / 'india.mbtiles'
temporary = root / 'india.mbtiles.partial'
if destination.exists() or temporary.exists():
    raise SystemExit('Destination or partial file already exists. No files were changed.')
digest = hashlib.sha256()
try:
    with temporary.open('xb') as output:
        for name in manifest['parts']:
            with (parts / name).open('rb') as source:
                while block := source.read(8 * 1024 * 1024):
                    output.write(block)
                    digest.update(block)
    if temporary.stat().st_size != manifest['size'] or digest.hexdigest() != manifest['sha256']:
        raise ValueError('Checksum mismatch. Run git lfs pull before restoring.')
    temporary.rename(destination)
except Exception:
    if temporary.exists():
        temporary.unlink()
    raise
print(f'Restored {destination}')

"""Verify the checked-in reference WAV fixtures against their locked hashes."""
import hashlib
import json
from pathlib import Path

root = Path(__file__).resolve().parents[1] / "Tests" / "fixtures" / "reference"
manifest = json.loads((root / "sha256.json").read_text())
for name, expected in manifest.items():
    actual = hashlib.sha256((root / name).read_bytes()).hexdigest()
    if actual != expected:
        raise SystemExit(f"Fixture checksum mismatch: {name}")
print(f"Verified {len(manifest)} reference fixtures")

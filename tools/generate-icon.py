"""Regenerate TurdPolish's icon assets from assets/turd_polish_icon.jpeg. Requires Pillow and NumPy."""

from pathlib import Path
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "assets"
ASSETS.mkdir(exist_ok=True)

source = Image.open(ASSETS / "turd_polish_icon.jpeg").convert("RGB")
pixels = np.asarray(source).astype(np.int32)
warm = (pixels[:, :, 0] - pixels[:, :, 2] > 25) & (pixels[:, :, 0] > 60)
ys, xs = warm.nonzero()
left, right, top, bottom = int(xs.min()), int(xs.max()), int(ys.min()), int(ys.max())

# Crop a square around the copper emblem with a small dark margin.
side = max(right - left + 1, bottom - top + 1)
side += round(side * 0.08)
cx, cy = (left + right + 1) / 2.0, (top + bottom + 1) / 2.0
x0 = max(0, round(cx - side / 2.0))
y0 = max(0, round(cy - side / 2.0))
x1 = min(source.width, x0 + side)
y1 = min(source.height, y0 + side)
image = source.crop((x0, y0, x1, y1)).resize((1024, 1024), Image.Resampling.LANCZOS)

image.save(ASSETS / "TurdPolishIcon.png", optimize=True)
image.resize((256, 256), Image.Resampling.LANCZOS).save(ASSETS / "TurdPolishLogo.png", optimize=True)
image.resize((64, 64), Image.Resampling.LANCZOS).save(ASSETS / "TurdPolishTray.png", optimize=True)
image.save(ASSETS / "TurdPolish.ico", sizes=[(n, n) for n in (16, 20, 24, 32, 40, 48, 64, 128, 256)])

"""Regenerate MicForge's icon assets. Requires Pillow."""

from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "assets"
ASSETS.mkdir(exist_ok=True)

# The five equalizer bars match the mark in the plugin header.
size = 1024
image = Image.new("RGBA", (size, size))
draw = ImageDraw.Draw(image)
draw.rounded_rectangle((40, 40, 984, 984), radius=220, fill="#102026")
draw.rounded_rectangle((43, 43, 981, 981), radius=217, outline="#2C6662", width=6)
for x, height in zip((244, 378, 512, 646, 780), (190, 350, 520, 325, 210)):
    draw.rounded_rectangle((x - 37, 512 - height // 2, x + 37, 512 + height // 2),
                           radius=37, fill="#42D8C6")

image.save(ASSETS / "MicForgeIcon.png", optimize=True)
image.resize((64, 64), Image.Resampling.LANCZOS).save(ASSETS / "MicForgeTray.png", optimize=True)
image.save(ASSETS / "MicForge.ico", sizes=[(n, n) for n in (16, 20, 24, 32, 40, 48, 64, 128, 256)])

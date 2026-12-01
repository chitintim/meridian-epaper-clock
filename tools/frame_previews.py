from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
IMAGES = ROOT / "docs" / "images"
for name in ("home", "settings", "wifi-setup"):
    with Image.open(IMAGES / f"{name}.ppm") as image:
        image.save(IMAGES / f"{name}.png", optimize=True)

screen = Image.open(IMAGES / "home.png").convert("RGB")
canvas = Image.new("RGB", (1000, 720), "#e9edf1")
draw = ImageDraw.Draw(canvas)
draw.rounded_rectangle((62, 50, 938, 668), radius=34, fill="#20252a")
draw.rounded_rectangle((88, 72, 912, 652), radius=12, fill="#0c0e10")
canvas.paste(screen, (100, 90))
try:
    font = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial.ttf", 20)
    small = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial.ttf", 16)
except OSError:
    font = small = ImageFont.load_default()
draw.text((100, 28), "Meridian e-paper clock", fill="#26313b", font=font)
for x, label in ((255, "LEFT"), (500, "RIGHT"), (745, "GREEN / OK")):
    draw.rounded_rectangle((x - 42, 674, x + 42, 696), radius=9, fill="#4b555e" if label != "GREEN / OK" else "#438a61")
    width = draw.textbbox((0, 0), label, font=small)[2]
    draw.text((x - width / 2, 700), label, fill="#4c5964", font=small)
canvas.save(IMAGES / "device-preview.png", optimize=True)
print("Wrote PNG previews to docs/images")

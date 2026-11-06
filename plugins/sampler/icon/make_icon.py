# Draws the OB SPL3000 app icon: a 4 x 4 grid of soft grey pads on a charcoal body, one pad lit in the
# dusty blue accent, and a thin backlit-green LCD strip on top. No outside artwork, no maker's logo.
#   python3 make_icon.py OBSPL3000.png
import sys
from PIL import Image, ImageDraw, ImageFilter

S = 2048
OUT = sys.argv[1] if len(sys.argv) > 1 else "OBSPL3000.png"

img = Image.new("RGB", (S, S), (26, 26, 28))
d = ImageDraw.Draw(img, "RGBA")

# LCD strip
d.rounded_rectangle((300, 250, S - 300, 420), 28, fill=(169, 181, 142))
for i in range(7):  # a few "characters"
    x = 360 + i * 120
    d.rectangle((x, 300, x + 70, 370), fill=(31, 42, 28, 200 if i % 3 else 120))

# pads
x0, y0, x1, y1 = 300, 540, S - 300, S - 260
gap = 56
w = (x1 - x0 - 3 * gap) / 4
h = (y1 - y0 - 3 * gap) / 4
lit = {(1, 2), (3, 0)}
shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
sd = ImageDraw.Draw(shadow)
for r in range(4):
    for c in range(4):
        px, py = x0 + c * (w + gap), y0 + r * (h + gap)
        sd.rounded_rectangle((px, py + 18, px + w, py + h + 18), 40, fill=(0, 0, 0, 150))
shadow = shadow.filter(ImageFilter.GaussianBlur(14))
img.paste(shadow, (0, 0), shadow)
d = ImageDraw.Draw(img, "RGBA")
for r in range(4):
    for c in range(4):
        px, py = x0 + c * (w + gap), y0 + r * (h + gap)
        col = (143, 179, 217) if (r, c) in lit else (78, 78, 83)
        d.rounded_rectangle((px, py, px + w, py + h), 40, fill=col)
        d.rounded_rectangle((px + 8, py + 8, px + w - 8, py + h * 0.45), 34, fill=(255, 255, 255, 14))

img.save(OUT)

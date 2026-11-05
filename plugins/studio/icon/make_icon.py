# Draws the OB Studio app icon: a clip grid (Session view) on a charcoal body, a few clips lit in the
# OpenBeatz track colours, one recording clip in red, and a thin level meter on the right.
# No outside artwork.   python3 make_icon.py OBStudio.png
import sys
from PIL import Image, ImageDraw, ImageFilter

S = 2048
OUT = sys.argv[1] if len(sys.argv) > 1 else "OBStudio.png"
img = Image.new("RGB", (S, S), (18, 19, 21))
d = ImageDraw.Draw(img, "RGBA")

cols, rows = 4, 5
x0, y0, x1, y1 = 260, 300, S - 420, S - 300
gap = 44
w = (x1 - x0 - (cols - 1) * gap) / cols
h = (y1 - y0 - (rows - 1) * gap) / rows
colours = [(232, 176, 74), (111, 191, 115), (111, 168, 220), (180, 138, 216)]
lit = {(0, 0), (1, 1), (2, 0), (3, 2), (0, 2), (2, 3), (1, 3)}
rec = (3, 0)
shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
sd = ImageDraw.Draw(shadow)
for c in range(cols):
    for r in range(rows):
        px, py = x0 + c * (w + gap), y0 + r * (h + gap)
        sd.rounded_rectangle((px, py + 14, px + w, py + h + 14), 30, fill=(0, 0, 0, 140))
shadow = shadow.filter(ImageFilter.GaussianBlur(12))
img.paste(shadow, (0, 0), shadow)
d = ImageDraw.Draw(img, "RGBA")
for c in range(cols):
    for r in range(rows):
        px, py = x0 + c * (w + gap), y0 + r * (h + gap)
        if (c, r) == rec:
            col = (217, 84, 74)
        elif (c, r) in lit:
            col = colours[c]
        else:
            col = (42, 43, 46)
        d.rounded_rectangle((px, py, px + w, py + h), 30, fill=col)
        if (c, r) in lit or (c, r) == rec:
            # a play triangle / record dot
            cx, cy = px + 70, py + h / 2
            if (c, r) == rec:
                d.ellipse((cx - 30, cy - 30, cx + 30, cy + 30), fill=(255, 245, 240, 230))
            else:
                d.polygon([(cx - 22, cy - 32), (cx - 22, cy + 32), (cx + 32, cy)], fill=(18, 19, 21, 200))
# meter
mx = S - 300
d.rounded_rectangle((mx, y0, mx + 80, y1), 30, fill=(42, 43, 46))
level = y0 + (y1 - y0) * 0.35
d.rounded_rectangle((mx, level, mx + 80, y1), 30, fill=(111, 191, 115))
d.rounded_rectangle((mx, level, mx + 80, level + 160), 30, fill=(232, 176, 74))
img.save(OUT)

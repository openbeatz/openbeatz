# Draws the OpenBeatz Tonewheel app icon: nine drawbars pulled out in a classic registration, brown,
# white and black tips, over a dark panel with a warm valve glow. No outside artwork, no maker's logo.
#   python3 make_icon.py OpenBeatzTonewheel.png
import sys
from PIL import Image, ImageDraw, ImageFilter

S = 2048
OUT = sys.argv[1] if len(sys.argv) > 1 else "OpenBeatzTonewheel.png"

img = Image.new("RGB", (S, S), (20, 17, 15))
glow = Image.new("L", (S, S), 0)
ImageDraw.Draw(glow).ellipse((260, 700, S - 260, S + 300), fill=255)
glow = glow.filter(ImageFilter.GaussianBlur(300))
img.paste((168, 92, 30), (0, 0), glow.point(lambda v: int(v * 0.7)))
d = ImageDraw.Draw(img, "RGBA")

bars = [8, 8, 8, 6, 0, 0, 0, 0, 3]                 # a soulful "88 8600 003"
tips = [(110, 65, 40), (110, 65, 40), (236, 229, 214), (236, 229, 214), (27, 26, 25),
        (236, 229, 214), (27, 26, 25), (27, 26, 25), (236, 229, 214)]
x0, x1 = 300, S - 300
top, bottom = 330, 1760
pitch = (x1 - x0) / 9
w = pitch * 0.6
step = (bottom - top - 190) / 8
for i, (v, c) in enumerate(zip(bars, tips)):
    cx = x0 + pitch * (i + 0.5)
    d.rounded_rectangle((cx - w / 2 - 14, top - 40, cx + w / 2 + 14, bottom + 30), 36, fill=(12, 11, 10, 230))
    end = top + 190 + step * v
    d.rectangle((cx - w * 0.17, top - 20, cx + w * 0.17, end - 150), fill=(74, 68, 61))
    for k in range(1, v):
        y = top + 190 + step * k - 95
        d.rectangle((cx - w * 0.12, y, cx + w * 0.12, y + 6), fill=(140, 130, 118))
    d.rounded_rectangle((cx - w / 2, end - 190 + 18, cx + w / 2, end + 18), 30, fill=(0, 0, 0, 120))
    d.rounded_rectangle((cx - w / 2, end - 190, cx + w / 2, end), 30, fill=c)
    hl = tuple(min(255, int(ch * 1.25) + 18) for ch in c)
    d.rounded_rectangle((cx - w / 2 + 16, end - 178, cx + w / 2 - 16, end - 150), 14, fill=hl + (110,))

img = img.resize((1024, 1024), Image.LANCZOS)
img.save(OUT)
print("wrote", OUT)

# Draws the OpenBeatz Poly app icon: an 80s-style polysynth seen from the front, a charcoal
# panel with rows of faders in warm colours above the keys, in a soft late-night glow.
# No outside artwork, no maker's logo.   python3 make_icon.py OpenBeatzPoly.png
import math, random, sys
from PIL import Image, ImageDraw, ImageFilter

S = 2048
OUT = sys.argv[1] if len(sys.argv) > 1 else "OpenBeatzPoly.png"
rng = random.Random(11)

# Background: deep plum-to-charcoal with a warm coral glow behind the synth.
img = Image.new("RGB", (S, S), (20, 16, 22))
grad = Image.new("L", (1, S))
for y in range(S):
    grad.putpixel((0, y), int(255 * (y / S) ** 1.4))
img.paste((12, 10, 14), (0, 0), grad.resize((S, S)))
glow = Image.new("L", (S, S), 0)
ImageDraw.Draw(glow).ellipse((150, 300, S - 150, S - 300), fill=255)
glow = glow.filter(ImageFilter.GaussianBlur(280))
img.paste((170, 70, 60), (0, 0), glow.point(lambda v: int(v * 0.7)))
d = ImageDraw.Draw(img, "RGBA")

L, R = 210, S - 210
top, panel_bottom, keys_bottom = 560, 1300, 1640

# body and panel
d.rounded_rectangle((L, top, R, keys_bottom), 46, fill=(34, 34, 37))
d.rounded_rectangle((L, top, R, keys_bottom), 46, outline=(76, 76, 82), width=8)
d.rounded_rectangle((L + 40, top + 40, R - 40, panel_bottom), 24, fill=(44, 44, 48))

# colour stripes for the sections
cols = [(185, 163, 255), (255, 123, 84), (255, 179, 71), (99, 197, 181)]
sec_w = (R - L - 80) / 4
for i, c in enumerate(cols):
    x0 = L + 40 + i * sec_w + 18
    d.rounded_rectangle((x0, top + 70, x0 + sec_w - 36, top + 92), 10, fill=c + (230,))

# faders: four per section, caps at different heights
for i, c in enumerate(cols):
    for k in range(4):
        cx = L + 40 + i * sec_w + sec_w * (k + 0.5) / 4
        y0, y1 = top + 150, panel_bottom - 70
        d.rounded_rectangle((cx - 9, y0, cx + 9, y1), 9, fill=(10, 10, 11))
        for t in range(11):
            ty = y1 - (y1 - y0) * t / 10
            d.line((cx - 34, ty, cx - 18, ty), fill=(160, 155, 148, 90), width=4)
        h = rng.uniform(0.15, 0.9)
        cy = y1 - (y1 - y0) * h
        d.rounded_rectangle((cx - 6, cy, cx + 6, y1), 6, fill=c + (150,))
        d.rounded_rectangle((cx - 44, cy - 26 + 6, cx + 44, cy + 26 + 6), 10, fill=(0, 0, 0, 120))
        d.rounded_rectangle((cx - 44, cy - 26, cx + 44, cy + 26), 10, fill=(214, 212, 207))
        d.rounded_rectangle((cx - 44, cy, cx + 44, cy + 26), 10, fill=(150, 148, 143))
        d.rectangle((cx - 36, cy - 4, cx + 36, cy + 4), fill=c)

# keys
kx0, kx1 = L + 40, R - 40
ky0, ky1 = panel_bottom + 40, keys_bottom - 30
n = 15
kw = (kx1 - kx0) / n
for i in range(n):
    x = kx0 + i * kw
    d.rounded_rectangle((x + 4, ky0, x + kw - 4, ky1), 10, fill=(242, 237, 228))
    d.rectangle((x + 4, ky1 - 40, x + kw - 4, ky1 - 10), fill=(214, 208, 198))
for i in range(n - 1):
    if i % 7 in (2, 6):
        continue
    x = kx0 + (i + 1) * kw
    d.rounded_rectangle((x - kw * 0.3, ky0, x + kw * 0.3, ky0 + (ky1 - ky0) * 0.6), 8, fill=(22, 22, 24))

img = img.filter(ImageFilter.SMOOTH)
img.save(OUT)
print("wrote", OUT)

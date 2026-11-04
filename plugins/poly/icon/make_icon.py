# Draws the OpenBeatz Poly app icon: an 80s-style polysynth seen from above at an angle, with a
# charcoal panel, colour-coded sections, rows of faders, and the keys. No outside artwork, no
# maker's logo.   python3 make_icon.py OpenBeatzPoly.png
import math, random, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

S = 2048
OUT = sys.argv[1] if len(sys.argv) > 1 else "OpenBeatzPoly.png"
rng = random.Random(11)

# Background: deep dusk purple to warm coral glow (lofi sunset).
img = Image.new("RGB", (S, S), (20, 14, 26))
top = Image.new("RGB", (S, S), (255, 120, 90))
mask = Image.new("L", (S, S), 0)
ImageDraw.Draw(mask).ellipse((150, 120, S - 150, S - 420), fill=255)
mask = mask.filter(ImageFilter.GaussianBlur(300))
img.paste(top, (0, 0), mask.point(lambda v: int(v * 0.55)))
d = ImageDraw.Draw(img, "RGBA")

# Synth body
L, R = 170, S - 170
body = (L, 560, R, 1640)
shadow = Image.new("L", (S, S), 0)
ImageDraw.Draw(shadow).rounded_rectangle((L + 20, 600, R + 20, 1700), 60, fill=200)
shadow = shadow.filter(ImageFilter.GaussianBlur(40))
img.paste((0, 0, 0), (0, 0), shadow)
d = ImageDraw.Draw(img, "RGBA")
d.rounded_rectangle(body, 50, fill=(36, 35, 33))
d.rounded_rectangle(body, 50, outline=(90, 86, 80), width=8)
# metal end caps
for x0 in (L, R - 70):
    d.rounded_rectangle((x0, 560, x0 + 70, 1640), 40, fill=(74, 70, 67))

# Panel with colour stripes and faders
panel = (L + 100, 620, R - 100, 1150)
d.rounded_rectangle(panel, 24, fill=(28, 27, 26))
cols = [(255, 138, 92), (255, 193, 94), (111, 211, 196), (127, 180, 255), (199, 155, 255), (155, 227, 138)]
nsec = len(cols)
w = (panel[2] - panel[0] - 40) / nsec
for i, c in enumerate(cols):
    x0 = panel[0] + 20 + i * w
    d.rounded_rectangle((x0 + 8, panel[1] + 30, x0 + w - 8, panel[1] + 52), 8, fill=c)
    for k in range(2):
        fx = x0 + w * (0.3 + 0.4 * k)
        d.rounded_rectangle((fx - 9, panel[1] + 100, fx + 9, panel[3] - 40), 9, fill=(0, 0, 0))
        pos = rng.uniform(0.15, 0.85)
        fy = panel[1] + 100 + pos * (panel[3] - 140 - panel[1] - 100)
        d.rectangle((fx - 7, fy + 30, fx + 7, panel[3] - 42), fill=c + (130,))
        d.rounded_rectangle((fx - 40, fy - 2, fx + 40, fy + 58), 10, fill=(60, 57, 54), outline=(10, 10, 10), width=4)
        d.rectangle((fx - 32, fy + 24, fx + 32, fy + 32), fill=c)

# Keys
kx0, kx1 = L + 100, R - 100
ky0, ky1 = 1200, 1600
n = 14
kw = (kx1 - kx0) / n
for i in range(n):
    x = kx0 + i * kw
    d.rounded_rectangle((x + 4, ky0, x + kw - 4, ky1), 14, fill=(242, 237, 228))
for i in range(n - 1):
    if i % 7 in (2, 6):
        continue
    x = kx0 + (i + 1) * kw - kw * 0.3
    d.rounded_rectangle((x, ky0, x + kw * 0.6, ky0 + (ky1 - ky0) * 0.6), 10, fill=(24, 22, 21))

# Badge
try:
    big = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 150)
except OSError:
    big = ImageFont.load_default()
d.text((S / 2, 330), "OB POLY", font=big, fill=(250, 240, 226), anchor="mm")
d.rounded_rectangle((S / 2 - 330, 430, S / 2 + 330, 446), 8, fill=(255, 138, 92))

img = img.resize((1024, 1024), Image.LANCZOS)
img.save(OUT)
print("wrote", OUT)

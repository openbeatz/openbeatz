# Draws the OpenBeatz Penta app icon: a late-70s style two-oscillator polysynth seen from the
# front: black panel with rows of round knobs, five glowing voice lights, walnut end cheeks and
# the keys, in a warm amber late-night glow. No outside artwork, no maker's logo.
#   python3 make_icon.py OpenBeatzPenta.png
import math, random, sys
from PIL import Image, ImageDraw, ImageFilter

S = 2048
OUT = sys.argv[1] if len(sys.argv) > 1 else "OpenBeatzPenta.png"
rng = random.Random(5)

# Background: deep brown-black with an amber glow behind the synth.
img = Image.new("RGB", (S, S), (22, 16, 12))
grad = Image.new("L", (1, S))
for y in range(S):
    grad.putpixel((0, y), int(255 * (y / S) ** 1.3))
img.paste((10, 8, 7), (0, 0), grad.resize((S, S)))
glow = Image.new("L", (S, S), 0)
ImageDraw.Draw(glow).ellipse((120, 260, S - 120, S - 260), fill=255)
glow = glow.filter(ImageFilter.GaussianBlur(300))
img.paste((190, 110, 40), (0, 0), glow.point(lambda v: int(v * 0.75)))
d = ImageDraw.Draw(img, "RGBA")

L, R = 170, S - 170
top, panel_bottom, keys_bottom = 560, 1290, 1640
cheek = 120

# walnut end cheeks
for x0 in (L, R - cheek):
    d.rounded_rectangle((x0, top - 30, x0 + cheek, keys_bottom), 34, fill=(96, 56, 30))
    for k in range(26):  # wood grain
        gx = x0 + 10 + k * (cheek - 20) / 26 + rng.uniform(-3, 3)
        shade = rng.randint(-26, 18)
        d.line((gx, top - 10, gx + rng.uniform(-8, 8), keys_bottom - 20),
               fill=(120 + shade, 72 + shade // 2, 38 + shade // 3, 120), width=rng.randint(2, 6))
    d.rounded_rectangle((x0, top - 30, x0 + cheek, keys_bottom), 34, outline=(60, 34, 18), width=6)

# body and black panel
bl, br = L + cheek, R - cheek
d.rectangle((bl, top, br, keys_bottom), fill=(24, 23, 22))
d.rectangle((bl + 24, top + 24, br - 24, panel_bottom), fill=(14, 14, 14))

# thin gold lines over the sections
secs = [(0.0, 0.36), (0.38, 0.62), (0.64, 1.0)]
pw_ = br - bl - 48
for a, b in secs:
    d.rectangle((bl + 24 + pw_ * a + 14, top + 64, bl + 24 + pw_ * b - 14, top + 72), fill=(212, 170, 92, 230))

# two rows of round knobs with white pointers
rows = [top + 210, top + 470]
for ry in rows:
    for i in range(7):
        cx = bl + 24 + pw_ * (i + 0.5) / 7
        r = 62
        d.ellipse((cx - r - 6, ry - r + 10, cx + r + 6, ry + r + 22), fill=(0, 0, 0, 140))
        d.ellipse((cx - r - 6, ry - r - 6, cx + r + 6, ry + r + 6), fill=(46, 45, 44))
        d.ellipse((cx - r + 6, ry - r + 6, cx + r - 6, ry + r - 6), fill=(30, 30, 30))
        d.ellipse((cx - r + 20, ry - r + 14, cx + r - 30, ry - 6), fill=(70, 68, 66, 90))
        ang = math.radians(rng.uniform(-135, 135) - 90)
        d.line((cx + math.cos(ang) * 14, ry + math.sin(ang) * 14, cx + math.cos(ang) * (r - 10), ry + math.sin(ang) * (r - 10)),
               fill=(238, 232, 220), width=12)

# five voice lights along the bottom of the panel, glowing amber
ly = panel_bottom - 90
lights = Image.new("L", (S, S), 0)
ld = ImageDraw.Draw(lights)
for i in range(5):
    cx = bl + 24 + pw_ * (0.3 + 0.1 * i)
    ld.ellipse((cx - 34, ly - 34, cx + 34, ly + 34), fill=255)
img.paste((255, 150, 50), (0, 0), lights.filter(ImageFilter.GaussianBlur(40)).point(lambda v: int(v * 0.8)))
d = ImageDraw.Draw(img, "RGBA")
for i in range(5):
    cx = bl + 24 + pw_ * (0.3 + 0.1 * i)
    d.ellipse((cx - 24, ly - 24, cx + 24, ly + 24), fill=(255, 176, 72))
    d.ellipse((cx - 10, ly - 14, cx + 6, ly - 2), fill=(255, 236, 190))

# keys
kx0, kx1 = bl + 24, br - 24
ky0, ky1 = panel_bottom + 40, keys_bottom - 30
n = 14
kw = (kx1 - kx0) / n
for i in range(n):
    x = kx0 + i * kw
    d.rounded_rectangle((x + 4, ky0, x + kw - 4, ky1), 10, fill=(242, 237, 228))
    d.rectangle((x + 4, ky1 - 40, x + kw - 4, ky1 - 10), fill=(214, 208, 198))
for i in range(n - 1):
    if i % 7 in (2, 6):
        continue
    x = kx0 + (i + 1) * kw
    d.rounded_rectangle((x - kw * 0.3, ky0, x + kw * 0.3, ky0 + (ky1 - ky0) * 0.6), 8, fill=(20, 20, 20))

img = img.filter(ImageFilter.SMOOTH)
img.save(OUT)
print("wrote", OUT)

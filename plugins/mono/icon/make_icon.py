# Draws the OpenBeatz Mono app icon: a 70s-style mono synth seen from the front, with wooden end
# cheeks, a black knob panel tilted up, pitch and mod wheels, and the keys. No outside artwork,
# no maker's logo.   python3 make_icon.py OpenBeatzMono.png
import math, random, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

S = 2048
OUT = sys.argv[1] if len(sys.argv) > 1 else "OpenBeatzMono.png"
rng = random.Random(7)

# Background: deep warm dark with an amber glow behind the synth.
img = Image.new("RGB", (S, S), (16, 12, 10))
glow = Image.new("L", (S, S), 0)
ImageDraw.Draw(glow).ellipse((200, 250, S - 200, S - 350), fill=255)
glow = glow.filter(ImageFilter.GaussianBlur(260))
img.paste((150, 72, 18), (0, 0), glow.point(lambda v: int(v * 0.75)))
d = ImageDraw.Draw(img, "RGBA")

def wood(box):
    x0, y0, x1, y1 = box
    d.rounded_rectangle(box, 40, fill=(112, 60, 28))
    for i in range(int(y0) + 6, int(y1) - 6, 7):  # grain
        v = rng.randint(-24, 18)
        wob = int(10 * math.sin(i / 37.0))
        d.line((x0 + 14 + wob, i, x1 - 14 + wob, i + rng.randint(-2, 2)), fill=(112 + v, 60 + v // 2, 28 + v // 3, 140), width=3)
    d.rounded_rectangle(box, 40, outline=(60, 30, 12), width=10)
    d.line((x0 + 22, y0 + 30, x0 + 22, y1 - 30), fill=(190, 120, 70, 120), width=8)

# Tilted-up front panel (black) between two wood cheeks.
L, R = 230, S - 230
panel = (L + 120, 520, R - 120, 1180)
wood((L, 460, L + 150, 1720))
wood((R - 150, 460, R, 1720))
d.rounded_rectangle(panel, 30, fill=(20, 19, 18))
d.rounded_rectangle(panel, 30, outline=(70, 66, 60), width=6)
# thin cream lines between sections
step = (panel[2] - panel[0]) / 6
for x in (panel[0] + step * 2, panel[0] + step * 4):
    d.line((x, panel[1] + 175, x, panel[3] - 50), fill=(200, 190, 170, 70), width=4)

def knob(cx, cy, r, ang):
    d.ellipse((cx - r - 10, cy - r - 10, cx + r + 10, cy + r + 10), fill=(8, 8, 8))
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(34, 32, 30), outline=(90, 86, 80), width=5)
    cr = r * 0.58
    d.ellipse((cx - cr, cy - cr, cx + cr, cy + cr), fill=(196, 192, 184), outline=(120, 116, 108), width=4)
    d.ellipse((cx - cr * 0.8, cy - cr * 0.9, cx + cr * 0.2, cy - cr * 0.1), fill=(235, 232, 226, 110))
    a = math.radians(ang)
    d.line((cx + r * 0.15 * math.sin(a), cy - r * 0.15 * math.cos(a), cx + r * 0.95 * math.sin(a), cy - r * 0.95 * math.cos(a)),
           fill=(245, 236, 214), width=12)
    # amber arc showing the setting
    d.arc((cx - r - 26, cy - r - 26, cx + r + 26, cy + r + 26), 135, 135 + (ang + 135) * 270 / 270, fill=(255, 160, 64), width=9)

rows = [panel[1] + 270, panel[1] + 500]
cols = [panel[0] + step * (i + 0.5) for i in range(6)]
for j, y in enumerate(rows):
    for i, x in enumerate(cols):
        knob(x, y, 66, rng.choice([-120, -70, -30, 10, 50, 100]))

# Amber pilot light top right.
lx, ly = panel[2] - 110, panel[1] + 95
g2 = Image.new("L", (S, S), 0)
ImageDraw.Draw(g2).ellipse((lx - 120, ly - 120, lx + 120, ly + 120), fill=255)
g2 = g2.filter(ImageFilter.GaussianBlur(50))
img.paste((255, 170, 70), (0, 0), g2.point(lambda v: int(v * 0.8)))
d = ImageDraw.Draw(img, "RGBA")
d.ellipse((lx - 40, ly - 40, lx + 40, ly + 40), fill=(255, 186, 90), outline=(120, 60, 10), width=6)

# Keybed in front: wheels on the left, keys on the right.
base = (L + 120, 1200, R - 120, 1720)
d.rounded_rectangle(base, 24, fill=(14, 13, 12))
wx0 = base[0] + 40
for k in range(2):
    x = wx0 + k * 110
    d.rounded_rectangle((x, base[1] + 90, x + 70, base[3] - 70), 14, fill=(0, 0, 0))
    wy = base[1] + 150 + k * 120
    d.rounded_rectangle((x + 6, wy, x + 64, wy + 150), 10, fill=(60, 56, 52))
    for yy in range(wy + 10, wy + 145, 14):
        d.line((x + 10, yy, x + 60, yy), fill=(20, 18, 16), width=4)
    d.line((x + 8, wy + 75, x + 62, wy + 75), fill=(255, 160, 64), width=6)

kx0, kx1 = base[0] + 290, base[2] - 30
ky0, ky1 = base[1] + 40, base[3] - 30
n = 10
kw = (kx1 - kx0) / n
for i in range(n):
    x = kx0 + i * kw
    d.rounded_rectangle((x + 4, ky0, x + kw - 4, ky1), 12, fill=(240, 236, 226))
    d.rectangle((x + 4, ky1 - 40, x + kw - 4, ky1 - 26), fill=(210, 204, 192))
for i in (0, 1, 3, 4, 5, 7, 8):
    x = kx0 + (i + 1) * kw - kw * 0.3
    d.rounded_rectangle((x, ky0, x + kw * 0.6, ky0 + (ky1 - ky0) * 0.6), 8, fill=(22, 20, 19))

# "OB MONO" badge on the panel's top edge.
try:
    big = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 110)
except OSError:
    big = ImageFont.load_default()
d.text((panel[0] + 70, panel[1] + 95), "OB MONO", font=big, fill=(242, 234, 216), anchor="lm")

img = img.resize((1024, 1024), Image.LANCZOS)
img.save(OUT)
print("wrote", OUT)

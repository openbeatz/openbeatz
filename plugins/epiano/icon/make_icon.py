# Draws the OpenBeatz EPiano app icon: a vintage electric piano, front view, warm studio light.
import math, random, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

S = 4096  # draw big, scale down for smooth edges
OUT = sys.argv[1]
img = Image.new("RGB", (S, S))
px = img.load()

# Background: warm walnut-brown radial glow.
cx, cy = S * 0.5, S * 0.42
for y in range(0, S, 4):
    for x in range(0, S, 4):
        d = math.hypot(x - cx, y - cy) / (S * 0.75)
        t = max(0.0, 1.0 - d)
        r = int(28 + 120 * t ** 1.6); g = int(18 + 70 * t ** 1.7); b = int(12 + 30 * t ** 2)
        for dy in range(4):
            for dx in range(4):
                px[x + dx, y + dy] = (r, g, b)

d = ImageDraw.Draw(img, "RGBA")
def rr(box, r, fill, outline=None, width=0):
    d.rounded_rectangle(box, r, fill=fill, outline=outline, width=width)

# Soft shadow under the instrument.
sh = Image.new("L", (S, S), 0)
ImageDraw.Draw(sh).rounded_rectangle((420, 1560, S - 420, 3080), 300, fill=200)
sh = sh.filter(ImageFilter.GaussianBlur(120))
img.paste((0, 0, 0), (0, 80), sh)
d = ImageDraw.Draw(img, "RGBA")

L, R = 360, S - 360
# Body: black tolex case with a slight top highlight.
rr((L, 1300, R, 2920), 220, fill=(22, 20, 19))
rng = random.Random(3)
for _ in range(60000):  # tolex grain
    x = rng.randint(L + 40, R - 40); y = rng.randint(1320, 2900)
    v = rng.randint(0, 22)
    d.point((x, y), fill=(40 + v, 37 + v, 35 + v, 120))
rr((L + 220, 1318, R - 220, 1360), 20, fill=(255, 255, 255, 22))

# Brushed-metal name rail.
rail = (L + 110, 1430, R - 110, 1820)
rr(rail, 70, fill=(176, 172, 164))
for i in range(rail[1] + 8, rail[3] - 8, 6):
    v = rng.randint(-12, 12)
    d.line((rail[0] + 40, i, rail[2] - 40, i), fill=(186 + v, 182 + v, 174 + v, 160), width=3)
rr(rail, 70, fill=None, outline=(120, 116, 110), width=10)
d.line((rail[0] + 60, rail[1] + 14, rail[2] - 60, rail[1] + 14), fill=(235, 232, 226, 200), width=10)

# Two chicken-head style knobs on the left of the rail, amber pilot light on the right.
for kx in (rail[0] + 300, rail[0] + 620):
    ky = (rail[1] + rail[3]) // 2
    d.ellipse((kx - 130, ky - 130, kx + 130, ky + 130), fill=(30, 28, 27), outline=(70, 66, 62), width=10)
    d.ellipse((kx - 95, ky - 95, kx + 95, ky + 95), fill=(48, 45, 43))
    ang = math.radians(-50 if kx < rail[0] + 400 else 30)
    d.line((kx, ky, kx + 110 * math.sin(ang), ky - 110 * math.cos(ang)), fill=(236, 226, 205), width=26)
lx, ly = rail[2] - 300, (rail[1] + rail[3]) // 2
glow = Image.new("L", (S, S), 0)
ImageDraw.Draw(glow).ellipse((lx - 260, ly - 260, lx + 260, ly + 260), fill=255)
glow = glow.filter(ImageFilter.GaussianBlur(110))
img.paste((255, 170, 70), (0, 0), glow.point(lambda v: v * 0.55))
d = ImageDraw.Draw(img, "RGBA")
d.ellipse((lx - 95, ly - 95, lx + 95, ly + 95), fill=(255, 176, 72), outline=(120, 70, 20), width=12)
d.ellipse((lx - 50, ly - 70, lx + 10, ly - 20), fill=(255, 236, 200, 200))

# "OB" badge in the middle of the rail.
try:
    font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf", 300)
except OSError:
    font = ImageFont.load_default()
bx = (rail[0] + rail[2]) // 2 + 120
by = (rail[1] + rail[3]) // 2
d.text((bx, by), "OB", font=font, fill=(52, 46, 40), anchor="mm")

# Keybed: cream keys with gaps and a dark key slip.
kb = (L + 110, 1900, R - 110, 2780)
rr((kb[0] - 20, kb[1] - 30, kb[2] + 20, kb[3] + 40), 40, fill=(12, 11, 10))
n = 17
kw = (kb[2] - kb[0]) / n
for i in range(n):
    x0 = kb[0] + i * kw + 8; x1 = kb[0] + (i + 1) * kw - 8
    d.rounded_rectangle((x0, kb[1], x1, kb[3]), 26, fill=(238, 226, 200))
    d.rectangle((x0, kb[3] - 90, x1, kb[3] - 10), fill=(214, 200, 172))
    d.line((x0 + 10, kb[1] + 10, x0 + 10, kb[3] - 100), fill=(255, 250, 238, 160), width=8)
blacks = [0, 1, 3, 4, 5]  # C# D# _ F# G# A# pattern per octave (7 white keys)
for i in range(n - 1):
    if i % 7 in (0, 1, 3, 4, 5):
        x = kb[0] + (i + 1) * kw
        bw = kw * 0.58
        d.rounded_rectangle((x - bw / 2, kb[1] - 6, x + bw / 2, kb[1] + (kb[3] - kb[1]) * 0.6), 22, fill=(18, 17, 16))
        d.rounded_rectangle((x - bw / 2 + 18, kb[1] + 10, x + bw / 2 - 18, kb[1] + (kb[3] - kb[1]) * 0.6 - 40), 16, fill=(44, 41, 39))

# Warm top light across everything.
over = Image.new("RGBA", (S, S), (0, 0, 0, 0))
od = ImageDraw.Draw(over)
for i in range(60):
    a = int(3 * (60 - i) / 60)
    od.ellipse((S * 0.5 - 1600 - i * 30, -900 - i * 30, S * 0.5 + 1600 + i * 30, 1300 + i * 30), fill=(255, 190, 110, a))
img = Image.alpha_composite(img.convert("RGBA"), over).convert("RGB")

img.resize((1024, 1024), Image.LANCZOS).save(OUT)
print("wrote", OUT)

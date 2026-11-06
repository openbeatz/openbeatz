# Draws the OpenBeatz FM app icon: an 80s-style FM keyboard, front view.
# Dark brown panel, green LCD, rows of coloured membrane buttons, data slider, keys.
# Our own drawing (no outside artwork, no maker's logo).
#   python3 plugins/fm/icon/make_icon.py plugins/fm/icon/OpenBeatzFM.png
import math, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

S = 4096
OUT = sys.argv[1]
img = Image.new("RGB", (S, S), (14, 16, 24))
d = ImageDraw.Draw(img, "RGBA")

# Background: midnight with a teal glow behind the synth.
glow = Image.new("L", (S, S), 0)
ImageDraw.Draw(glow).ellipse((300, 600, S - 300, S - 500), fill=255)
glow = glow.filter(ImageFilter.GaussianBlur(500))
img.paste((26, 70, 78), (0, 0), glow)
d = ImageDraw.Draw(img, "RGBA")

def rr(box, r, fill, outline=None, width=0):
    d.rounded_rectangle(box, r, fill=fill, outline=outline, width=width)

L, R, T, B = 300, S - 300, 1050, 3150
# Shadow
sh = Image.new("L", (S, S), 0)
ImageDraw.Draw(sh).rounded_rectangle((L + 40, T + 140, R - 40, B + 120), 200, fill=220)
sh = sh.filter(ImageFilter.GaussianBlur(110))
img.paste((0, 0, 0), (0, 0), sh)
d = ImageDraw.Draw(img, "RGBA")

# Body: dark chocolate-brown panel with a lighter top bevel.
rr((L, T, R, B), 170, fill=(46, 38, 34))
rr((L + 30, T + 24, R - 30, T + 70), 30, fill=(255, 255, 255, 26))
# Thin silver trim line under the control panel.
panelB = 2200
d.rectangle((L + 60, panelB, R - 60, panelB + 22), fill=(150, 150, 152))

# Green LCD with two lines of "text" blocks.
lx0, ly0, lx1, ly1 = L + 220, T + 230, L + 1500, T + 620
rr((lx0 - 30, ly0 - 30, lx1 + 30, ly1 + 30), 40, fill=(20, 18, 16))
rr((lx0, ly0, lx1, ly1), 24, fill=(120, 168, 86))
for row, n in ((0, 9), (1, 12)):
    for i in range(n):
        x = lx0 + 70 + i * 92
        y = ly0 + 70 + row * 160
        d.rectangle((x, y, x + 66, y + 104), fill=(38, 62, 32, 230))

# Data slider + small knob row under the LCD.
sx0, sy = L + 260, T + 860
rr((sx0, sy - 22, sx0 + 1150, sy + 22), 22, fill=(18, 16, 14))
rr((sx0 + 600, sy - 110, sx0 + 720, sy + 110), 26, fill=(200, 198, 192))
d.rectangle((sx0 + 600, sy - 6, sx0 + 720, sy + 6), fill=(60, 60, 60))

# Membrane buttons: rows of colour blocks, the classic 80s look.
colours = [(120, 44, 52), (150, 128, 96), (60, 120, 112), (196, 186, 160)]
bx0, by0 = L + 1700, T + 230
cols, w, h, gx, gy = 9, 165, 210, 36, 70
pattern = [
    [0, 0, 1, 1, 1, 2, 2, 2, 3],
    [0, 0, 1, 1, 1, 2, 2, 2, 3],
    [3, 3, 3, 3, 2, 2, 2, 1, 1],
]
for r_, row in enumerate(pattern):
    for c_ in range(cols):
        x = bx0 + c_ * (w + gx)
        y = by0 + r_ * (h + gy)
        col = colours[row[c_]]
        rr((x, y, x + w, y + h), 18, fill=col)
        rr((x + 10, y + 10, x + w - 10, y + 40), 12, fill=(255, 255, 255, 40))
        d.rectangle((x + 30, y - 34, x + w - 30, y - 22), fill=(220, 214, 200, 120))  # printed label

# Keys.
kT, kB = panelB + 60, B - 90
kL, kR = L + 90, R - 90
n_white = 15
kw = (kR - kL) / n_white
rr((kL - 20, kT - 20, kR + 20, kB + 20), 30, fill=(18, 15, 13))
for i in range(n_white):
    x0 = kL + i * kw + 6
    rr((x0, kT, x0 + kw - 12, kB), 22, fill=(238, 234, 224))
    rr((x0, kB - 70, x0 + kw - 12, kB), 22, fill=(205, 200, 188))
blacks = [0, 1, 3, 4, 5]
for i in range(n_white - 1):
    if i % 7 in blacks:
        cx = kL + (i + 1) * kw
        rr((cx - kw * 0.3, kT, cx + kw * 0.3, kT + (kB - kT) * 0.6), 18, fill=(22, 20, 19))
        rr((cx - kw * 0.22, kT + 10, cx + kw * 0.22, kT + 60), 10, fill=(255, 255, 255, 30))

# OB FM badge, top centre above the synth.
font = None
for path in ("/System/Library/Fonts/Supplemental/Arial Bold.ttf",
             "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
             "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"):
    try:
        font = ImageFont.truetype(path, 520); break
    except OSError:
        pass
if font is None:
    font = ImageFont.load_default()
text = "OB FM"
tw = d.textlength(text, font=font)
d.text(((S - tw) / 2, 340), text, font=font, fill=(79, 209, 197))
d.text(((S - tw) / 2, 340), text, font=font, fill=(79, 209, 197, 0), stroke_width=0)

img = img.resize((1024, 1024), Image.LANCZOS)
img.save(OUT)
print("wrote", OUT)

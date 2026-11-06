# Draws the OpenBeatz Piano app icon: a close look at a grand's keys under the black lid, a strip of
# red felt behind them and a soft ivory glow. No outside artwork, no maker's logo.
#   python3 make_icon.py OpenBeatzPiano.png
import sys
from PIL import Image, ImageDraw, ImageFilter

S = 2048
OUT = sys.argv[1] if len(sys.argv) > 1 else "OpenBeatzPiano.png"

img = Image.new("RGB", (S, S), (15, 16, 20))
glow = Image.new("L", (S, S), 0)
ImageDraw.Draw(glow).ellipse((200, 500, S - 200, S + 500), fill=255)
glow = glow.filter(ImageFilter.GaussianBlur(320))
img.paste((120, 104, 80), (0, 0), glow.point(lambda v: int(v * 0.55)))
d = ImageDraw.Draw(img, "RGBA")

# the lid: black lacquer with one long reflection
d.rectangle((0, 0, S, 640), fill=(10, 10, 12))
d.polygon([(0, 560), (S, 380), (S, 410), (0, 600)], fill=(255, 255, 255, 22))
# the red felt strip
d.rectangle((0, 640, S, 720), fill=(140, 47, 42))
d.rectangle((0, 712, S, 720), fill=(90, 28, 25))

# white keys in perspective-free front view, with black keys between
top, bottom = 720, 1900
n = 7
kw = S / n
for i in range(n):
    x0, x1 = i * kw + 6, (i + 1) * kw - 6
    d.rounded_rectangle((x0, top, x1, bottom), 26, fill=(243, 237, 224))
    d.rectangle((x0, bottom - 70, x1, bottom), fill=(214, 206, 190))
blacks = [0, 1, 3, 4, 5]  # after C, D, F, G, A
bw = kw * 0.58
for i in blacks:
    cx = (i + 1) * kw
    d.rounded_rectangle((cx - bw / 2 + 10, top - 4 + 14, cx + bw / 2 + 10, top + 700 + 14), 20, fill=(0, 0, 0, 90))
    d.rounded_rectangle((cx - bw / 2, top - 4, cx + bw / 2, top + 700), 20, fill=(20, 20, 23))
    d.rounded_rectangle((cx - bw / 2 + 22, top + 30, cx + bw / 2 - 22, top + 640), 14, fill=(48, 48, 54))

img = img.resize((1024, 1024), Image.LANCZOS)
img.save(OUT)
print("wrote", OUT)

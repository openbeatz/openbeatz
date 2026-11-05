# Draws the OpenBeatz Synths app icon: four synth faders in the four synths' colours on charcoal.
# python3 plugins/synths/icon/make_icon.py  -> icon/OpenBeatzSynths.png (1024x1024)
from PIL import Image, ImageDraw, ImageFont
import os

S = 1024
img = Image.new("RGB", (S, S), (29, 29, 31))
d = ImageDraw.Draw(img)
d.rounded_rectangle([60, 60, S - 60, S - 60], 120, fill=(42, 42, 45), outline=(65, 65, 70), width=6)
cols = [(255, 159, 67), (255, 123, 84), (232, 176, 74), (99, 197, 181)]
caps = [0.30, 0.55, 0.40, 0.68]
x0, w, gap = 200, 100, 64
for i, (c, v) in enumerate(zip(cols, caps)):
    x = x0 + i * (w + gap)
    d.rounded_rectangle([x + 38, 180, x + 62, 760], 12, fill=(20, 20, 22))
    y = 180 + (760 - 180) * v
    d.rounded_rectangle([x, y - 46, x + w, y + 46], 18, fill=c)
    d.rectangle([x + 10, y - 4, x + w - 10, y + 4], fill=(30, 30, 30))
try:
    f = ImageFont.truetype("DejaVuSans-Bold.ttf", 92)
except OSError:
    f = ImageFont.load_default()
t = "SYNTHS"
tw = d.textlength(t, font=f)
d.text(((S - tw) / 2, 805), t, font=f, fill=(243, 237, 226))
img.save(os.path.join(os.path.dirname(os.path.abspath(__file__)), "OpenBeatzSynths.png"))

# Draws the OpenBeatz Stage app icon: a stage keyboard with a little screen and a big knob, keys in
# the five instruments' colours. python3 plugins/stage/icon/make_icon.py -> icon/OpenBeatzStage.png
from PIL import Image, ImageDraw, ImageFont
import os

S = 1024
img = Image.new("RGB", (S, S), (29, 29, 31))
d = ImageDraw.Draw(img)
d.rounded_rectangle([60, 60, S - 60, S - 60], 120, fill=(42, 42, 45), outline=(65, 65, 70), width=6)
# keyboard body
d.rounded_rectangle([130, 250, S - 130, 760], 40, fill=(24, 24, 26))
# screen
d.rounded_rectangle([190, 300, 560, 440], 18, fill=(10, 12, 14), outline=(90, 90, 96), width=4)
try:
    small = ImageFont.truetype("DejaVuSans-Bold.ttf", 44)
    big = ImageFont.truetype("DejaVuSans-Bold.ttf", 92)
except OSError:
    small = big = ImageFont.load_default()
d.text((215, 318), "E-PIANO", font=small, fill=(217, 163, 91))
d.text((215, 378), "Neo Soul", font=small, fill=(243, 237, 226))
# big knob
d.ellipse([640, 290, 800, 450], fill=(55, 55, 60), outline=(120, 120, 126), width=6)
d.line([720, 300, 720, 350], fill=(243, 237, 226), width=10)
# keys in the instruments' colours
cols = [(217, 163, 91), (255, 159, 67), (255, 123, 84), (232, 176, 74), (99, 197, 181)]
n, x0, x1 = 10, 170, S - 170
w = (x1 - x0) / n
for i in range(n):
    c = cols[i % 5] if i in (1, 3, 5, 7, 9) else (236, 230, 220)
    d.rounded_rectangle([x0 + i * w + 4, 490, x0 + (i + 1) * w - 4, 720], 10, fill=c)
t = "STAGE"
tw = d.textlength(t, font=big)
d.text(((S - tw) / 2, 805), t, font=big, fill=(243, 237, 226))
img.save(os.path.join(os.path.dirname(os.path.abspath(__file__)), "OpenBeatzStage.png"))

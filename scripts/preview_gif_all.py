import sys, os
from PIL import Image

p = sys.argv[1]
out = sys.argv[2]
im = Image.open(p)
n = im.n_frames
cell = 220
sheet = Image.new("RGB", (n * cell, cell), (255, 255, 255))
for i in range(n):
    im.seek(i)
    f = im.convert("RGB").resize((cell, cell), Image.Resampling.LANCZOS)
    sheet.paste(f, (i * cell, 0))
sheet.save(out)
print("frames:", n, "->", out)

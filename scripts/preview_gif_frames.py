"""Extract first N frames of given GIFs into a contact sheet for review."""
import sys, os
from PIL import Image

gifs = sys.argv[1:-1]
out = sys.argv[-1]
cols = min(4, len(gifs))
cell = 220
rows = (len(gifs) + cols - 1) // cols
sheet = Image.new("RGB", (cols * cell, rows * cell), (255, 255, 255))
for i, p in enumerate(gifs):
    im = Image.open(p)
    im.seek(0)
    f = im.convert("RGB").resize((cell, cell), Image.Resampling.LANCZOS)
    sheet.paste(f, ((i % cols) * cell, (i // cols) * cell))
sheet.save(out)
print("Saved", out, sheet.size)

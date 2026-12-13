"""Build a labeled preview board: first frame of each state GIF in a dir."""
import glob
import os
import re
from PIL import Image, ImageDraw

DIR = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\bot5"
OUT = os.path.join(DIR, "states_preview.png")
COLS, ROWS = 4, 2
CELL, LABEL = 220, 34

order = ["coding_1", "idle_1", "hot_1", "ai_1", "offwork_1", "happy_1", "dizzy_1"]
files = {os.path.splitext(os.path.basename(p))[0]: p
         for p in glob.glob(os.path.join(DIR, "*.gif"))}

sheet = Image.new("RGB", (COLS * CELL, ROWS * (CELL + LABEL)), (255, 255, 255))
draw = ImageDraw.Draw(sheet)
for i, key in enumerate(order):
    if key not in files:
        continue
    im = Image.open(files[key])
    im.seek(0)
    frame = im.convert("RGB").resize((CELL, CELL), Image.Resampling.LANCZOS)
    col, row = i % COLS, i // COLS
    x, y = col * CELL, row * (CELL + LABEL)
    sheet.paste(frame, (x, y + LABEL))
    draw.text((x + 10, y + 10), key.replace("_1", ""), fill=(70, 55, 50))

sheet.save(OUT)
print("Saved", OUT, sheet.size)

"""Tile concept stills into a numbered review sheet."""
import os
import sys
import glob
from PIL import Image, ImageDraw

SRC = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\robot\concepts"
OUT = os.path.join(SRC, "concepts_sheet.png")
COLS, ROWS = 3, 2
CELL = 512
LABEL = 48

files = sorted(glob.glob(os.path.join(SRC, "concept_*.png")),
               key=lambda p: int(os.path.basename(p).split("_")[1].split(".")[0]))

sheet = Image.new("RGB", (COLS * CELL, ROWS * (CELL + LABEL)), (255, 255, 255))
draw = ImageDraw.Draw(sheet)
for idx, f in enumerate(files):
    im = Image.open(f).convert("RGB")
    im.thumbnail((CELL - 24, CELL - 24), Image.Resampling.LANCZOS)
    col, row = idx % COLS, idx // COLS
    x = col * CELL + (CELL - im.size[0]) // 2
    y = row * (CELL + LABEL) + LABEL + (CELL - im.size[1]) // 2
    sheet.paste(im, (x, y))
    draw.text((col * CELL + 16, row * (CELL + LABEL) + 14),
              f"#{idx + 1}", fill=(80, 60, 50))

sheet.save(OUT)
print("Saved", OUT, sheet.size)

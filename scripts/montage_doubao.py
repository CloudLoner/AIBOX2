import os, glob
from PIL import Image

PREV = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\doubao\out"
out = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\_review\doubao_preview.png"
os.makedirs(os.path.dirname(out), exist_ok=True)
files = sorted(glob.glob(os.path.join(PREV, "*_frames.png")))
cell_w, cell_h = 440, 352
cols = 2
rows = (len(files) + cols - 1) // cols
sheet = Image.new("RGB", (cols * cell_w, rows * cell_h), (255, 255, 255))
for i, p in enumerate(files):
    im = Image.open(p).convert("RGB").resize((cell_w, cell_h), Image.Resampling.LANCZOS)
    sheet.paste(im, ((i % cols) * cell_w, (i // cols) * cell_h))
sheet.save(out)
print("saved", out, [os.path.basename(f) for f in files])

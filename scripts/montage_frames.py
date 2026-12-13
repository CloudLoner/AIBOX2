import os, glob
from PIL import Image

PREV = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\girl04\out"
out = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\_review\04_p0_allframes.png"
files = sorted(glob.glob(os.path.join(PREV, "*_frames.png")))
cell_w, cell_h = 440, 352
cols = 2
rows = (len(files) + cols - 1) // cols
sheet = Image.new("RGB", (cols * cell_w, rows * cell_h), (255, 255, 255))
for i, p in enumerate(files):
    im = Image.open(p).convert("RGB")
    im = im.resize((cell_w, cell_h), Image.Resampling.LANCZOS)
    sheet.paste(im, ((i % cols) * cell_w, (i // cols) * cell_h))
sheet.save(out)
print("saved", out, sheet.size, [os.path.basename(f) for f in files])

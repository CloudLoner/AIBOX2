import os
from PIL import Image

PREV = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\girl04\out"
out = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\_review\04_batch2_allframes.png"
names = [
    "happy_4_frames.png", "coding_4_frames.png", "coding_5_frames.png",
    "idle_4_frames.png", "idle_5_frames.png", "call_2_frames.png",
    "water_2_frames.png", "alert_2_frames.png", "celebrate_2_frames.png",
    "offwork_4_frames.png",
]
cell_w, cell_h = 440, 352
cols = 2
rows = (len(names) + cols - 1) // cols
sheet = Image.new("RGB", (cols * cell_w, rows * cell_h), (255, 255, 255))
for i, n in enumerate(names):
    im = Image.open(os.path.join(PREV, n)).convert("RGB")
    im = im.resize((cell_w, cell_h), Image.Resampling.LANCZOS)
    sheet.paste(im, ((i % cols) * cell_w, (i // cols) * cell_h))
sheet.save(out)
print("saved", out, sheet.size)

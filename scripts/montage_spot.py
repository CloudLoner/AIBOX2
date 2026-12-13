import os
from PIL import Image

PREV = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\girl04\out"
out = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\_review\04_spotcheck.png"
names = ["dizzy_5_frames.png", "delivery_4_frames.png", "build_2_frames.png",
         "happy_8_frames.png", "alert_4_frames.png", "offwork_5_frames.png"]
cell_w, cell_h = 440, 352
cols = 2
rows = (len(names) + cols - 1) // cols
sheet = Image.new("RGB", (cols * cell_w, rows * cell_h), (255, 255, 255))
for i, n in enumerate(names):
    im = Image.open(os.path.join(PREV, n)).convert("RGB")
    im = im.resize((cell_w, cell_h), Image.Resampling.LANCZOS)
    sheet.paste(im, ((i % cols) * cell_w, (i // cols) * cell_h))
sheet.save(out)
print("saved", out)

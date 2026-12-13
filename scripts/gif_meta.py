import sys
from PIL import Image

for p in sys.argv[1:]:
    im = Image.open(p)
    frames = im.n_frames
    loop = im.info.get("loop")
    durs = [im.seek(i) or im.info.get("duration") for i in range(frames)]
    print(f"{p.split(chr(92))[-1]:16} size={im.size} frames={frames} loop={loop} dur={durs}")

import glob, os, re, sys
from PIL import Image

d = sys.argv[1] if len(sys.argv) > 1 else r"D:\Workspace\AIBOX\desk-companion\dist\pet-packs\06_gugu-penguin"
states = {"coding": 0, "idle": 8, "hot": 16, "ai": 24,
          "offwork": 32, "happy": 40, "dizzy": 48}
semantic = {"call": 56, "confirm": 60, "success": 64, "alert": 68,
            "water": 72, "rest": 76, "delivery": 80, "message": 84,
            "build": 88, "celebrate": 92}
files = sorted(glob.glob(os.path.join(d, "*.gif")))
print("total gifs:", len(files))
bad = 0
for p in files:
    n = os.path.basename(p).lower()
    stem = n.rsplit(".", 1)[0]
    m = re.match(r"(?:\d{2}_)?([a-z]+)_?(\d?)", stem)
    st, v = m.group(1), int(m.group(2) or 1)
    slot = (states.get(st) if st in states else semantic.get(st))
    slot_s = slot + v - 1 if slot is not None else "?"
    im = Image.open(p)
    frames = im.n_frames
    loop = im.info.get("loop")
    durs = [im.seek(i) or im.info.get("duration") for i in range(frames)]
    dur_ok = all(80 <= x <= 160 for x in durs)
    size_ok = im.size in ((220, 176), (440, 352))
    ok = size_ok and 1 <= frames <= 16 and loop == 0 and dur_ok
    if not ok:
        bad += 1
    print(f"{n:16} slot={slot_s!s:3} size={im.size} frames={frames} loop={loop} dur={durs[0]} {'OK' if ok else 'FAIL'}")
print("bad:", bad)

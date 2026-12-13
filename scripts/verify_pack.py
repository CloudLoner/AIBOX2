import glob, os, re
from PIL import Image

d = r"D:\Workspace\AIBOX\desk-companion\dist\pet-packs\04_pet-pack"
states = {"coding": 0, "idle": 8, "hot": 16, "ai": 24,
          "offwork": 32, "happy": 40, "dizzy": 48}
semantic = {"call": 56, "confirm": 60, "success": 64, "alert": 68,
            "water": 72, "rest": 76, "delivery": 80, "message": 84,
            "build": 88, "celebrate": 92}

files = sorted(glob.glob(os.path.join(d, "*.gif")))
print("total gifs:", len(files))
seen_state, seen_sem = {}, {}
for p in files:
    n = os.path.basename(p).lower()
    stem = n.rsplit(".", 1)[0]
    m = re.match(r"(?:\d{2}_)?([a-z]+)_?(\d?)", stem)
    st, v = m.group(1), int(m.group(2) or 1)
    im = Image.open(p)
    frames = im.n_frames
    loop = im.info.get("loop")
    durs = [im.seek(i) or im.info.get("duration") for i in range(frames)]
    dur_ok = all(80 <= x <= 160 for x in durs)
    size_ok = im.size in ((220, 176), (440, 352))
    tag = "OK" if (size_ok and 1 <= frames <= 16 and loop == 0 and dur_ok) else "CHECK"
    slot = (states.get(st) if st in states else semantic.get(st))
    slot_s = slot + v - 1 if slot is not None else "?"
    print(f"{n:18} slot={slot_s!s:3} size={im.size} frames={frames} loop={loop} dur={durs[0]} {tag}")
    if st in states:
        seen_state.setdefault(st, []).append(v)
    else:
        seen_sem.setdefault(st, []).append(v)

print("\n== state coverage ==")
for k, base in states.items():
    have = sorted(seen_state.get(k, []))
    miss = [x for x in range(1, 9) if x not in have]
    print(f"{k:9} have={have} missing={miss}")
print("\n== semantic coverage ==")
for k, base in semantic.items():
    have = sorted(seen_sem.get(k, []))
    miss = [x for x in range(1, 5) if x not in have]
    print(f"{k:9} have={have} missing={miss}")

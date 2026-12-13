"""Preview-only generator: new pet-pack animations that follow PET_PACK_SPEC.md.

Nothing here touches dist/pet-pack/ (the already-imported pack). Output goes to
assets/pet_preview/ so the result can be reviewed before importing.

Usage:
    python gen_pet_gifs_preview.py            # generate all previews + contact sheets
    python gen_pet_gifs_preview.py hot_2      # generate a single one
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_pet_gifs as G  # reuse the Pudding Cat drawing kit (palette + helpers)
from PIL import Image, ImageDraw

OUT_DIR = r"D:\Workspace\AIBOX\desk-companion\assets\pet_preview"
os.makedirs(OUT_DIR, exist_ok=True)

W, H = G.W, G.H
OUT_W, OUT_H = G.OUT_W, G.OUT_H
BOTTOM = 296  # 2x canvas y of the cat's bottom edge, kept fixed while melting
               # (leaves the ~8% bottom margin the spec reserves for the speech bubble)


def new_canvas():
    img = Image.new("RGBA", (W, H), G.BG)
    return img, ImageDraw.Draw(img, "RGBA")


def save_gif(name, frames, durations):
    out_frames = []
    for f in frames:
        small = f.convert("RGB").resize((OUT_W, OUT_H), Image.Resampling.LANCZOS)
        out_frames.append(small.quantize(colors=256, method=Image.Quantize.MEDIANCUT,
                                         dither=Image.Dither.NONE))
    path = os.path.join(OUT_DIR, name)
    out_frames[0].save(path, save_all=True, append_images=out_frames[1:],
                       duration=durations, loop=0, optimize=False)
    print(f"Saved {name}: {len(out_frames)} frames, {os.path.getsize(path)} bytes")
    return out_frames


def save_sheet(name, frames, cols=4):
    rows = math.ceil(len(frames) / cols)
    sheet = Image.new("RGB", (cols * OUT_W, rows * OUT_H), (255, 255, 255))
    for i, f in enumerate(frames):
        small = f.convert("RGB").resize((OUT_W, OUT_H), Image.Resampling.LANCZOS)
        sheet.paste(small, ((i % cols) * OUT_W, (i // cols) * OUT_H))
    path = os.path.join(OUT_DIR, name)
    sheet.save(path)
    print(f"Saved {name}: {sheet.size[0]}x{sheet.size[1]}")


# =====================================================================
# hot_2.gif: "融化成布丁" — overheated cat slowly melts into a puddle,
# holds, then boings back. 12 frames, loop=0.
# =====================================================================
def gen_hot_2():
    # melt amount per frame: 0 = normal, 1 = fully puddled, <0 = stretch overshoot
    melts = [0.00, 0.10, 0.26, 0.44, 0.62, 0.80, 0.93, 1.00, 0.97, 0.68, 0.34, -0.06]
    durations = [120, 110, 110, 110, 110, 120, 140, 150, 150, 110, 110, 120]
    frames = []
    for i, m in enumerate(melts):
        img, d = new_canvas()
        sx = 1.0 + 0.28 * m
        sy = 1.0 - 0.34 * m
        ry = 98 * sy
        cy = int(BOTTOM - 6 - ry)
        cx = 220
        melt = max(0.0, m)

        # Floor shadow grows with the puddle
        G.ellipse_c(d, cx, BOTTOM + 10, int(105 + 70 * melt), int(14 + 4 * melt),
                    fill=G.SHADOW, outline=None)

        G.draw_cat_base(d, cx, cy, sx=sx, sy=sy,
                        ear_l_droop=0.12 + 0.38 * melt,
                        ear_r_droop=0.12 + 0.38 * melt,
                        tail_sway=i * 0.9, show_shadow=False,
                        body_tint=(255, 246, 244, 255))

        G.draw_blush(d, cx, cy, hot=melt > 0.3, extra=melt > 0.6)

        if melt < 0.15:
            eye_st = "normal"
        elif melt < 0.45:
            eye_st = "half_blink"
        else:
            eye_st = "squeeze"
        G.draw_eyes(d, cx, cy, style=eye_st, look_y=4 if melt < 0.15 else 0)

        if m < 0.0:
            G.draw_mouth(d, cx, cy, style="o")       # boing back
        elif melt < 0.2:
            G.draw_mouth(d, cx, cy, style="w")
        elif melt < 0.55:
            G.draw_mouth(d, cx, cy, style="wavy")
        else:
            G.draw_mouth(d, cx, cy, style="pant")

        # Melted puddle in front of the body: a merged blob (outline pass + inset
        # fill pass) that swallows the body's bottom edge, so it reads as one
        # melting silhouette instead of a cat sitting on a plate.
        if melt > 0.05:
            prx = 112 * sx + 18 * melt
            pry = 14 + 10 * melt
            py = BOTTOM - 2
            blobs = [(cx, py, prx, pry)]
            for side in (-1, 1):
                for k, (off, r) in enumerate([(0.55, 1.0), (0.84, 0.82), (1.04, 0.58)]):
                    wob = math.sin(i * 1.7 + side * 1.3 + k) * 3 * melt
                    blobs.append((cx + side * prx * off,
                                  py + 4 + wob,
                                  36 * r * (0.45 + 0.55 * melt),
                                  20 * r * (0.45 + 0.55 * melt)))
            for bx, by, brx, bry in blobs:
                G.ellipse_c(d, int(bx), int(by), int(brx), int(bry),
                            fill=G.FUR, outline=G.OUTLINE, width=G.LW)
            for bx, by, brx, bry in blobs:
                G.ellipse_c(d, int(bx), int(by), max(1, int(brx) - G.LW), max(1, int(bry) - G.LW),
                            fill=G.FUR, outline=None)
            # glossy highlight on the puddle
            G.ellipse_c(d, cx - int(prx * 0.45), py + 2, int(18 + 14 * melt), 5,
                        fill=G.SHADE, outline=None)

        # Limp paws sinking into the puddle
        paw_y = cy + int(52 - 20 * melt)
        G.draw_paw(d, cx - int(74 + 34 * melt), paw_y, 22, 18, show_pads=melt < 0.5)
        G.draw_paw(d, cx + int(74 + 34 * melt), paw_y, 22, 18, show_pads=melt < 0.5)

        # Heat steam rising off the top of the head
        head_top = cy + 6 - int(ry)
        for k in range(3):
            t = ((i * 1.3 + k * 4) % 12) / 12.0
            sxk = cx - 40 + k * 40 + int(math.sin(i * 0.9 + k) * 7)
            syk = int(head_top - 14 - t * 46)
            col = (252, 165, 165, int(215 * (1.0 - t * 0.75)))
            d.arc([sxk - 9, syk - 13, sxk + 9, syk + 13], start=90, end=270, fill=col, width=5)

        # Flying sweat drops
        if melt > 0.05:
            G.draw_sweat(d, cx - int(118 + 20 * melt), 150 + (i % 4) * 16, s=14)
            G.draw_sweat(d, cx + int(124 + 20 * melt), 128 + ((i + 2) % 4) * 14, s=12)

        frames.append(img)

    out = save_gif("hot_2.gif", frames, durations)
    save_sheet("hot_2_sheet.png", out)


GENERATORS = {"hot_2": gen_hot_2}

if __name__ == "__main__":
    names = sys.argv[1:] or list(GENERATORS)
    for n in names:
        GENERATORS[n]()
    print("Preview animations generated into", OUT_DIR)

"""Slice 2x2 sprite sheets into 440x352 spec GIFs for 04_pet-pack.

Spec (PET_PACK_SPEC.md): 440x352 (5:4), 4 frames, 160 ms/frame, loop=0,
pure white bg, bottom-aligned with ~9% bottom margin, content 75~88% height.
"""
import os
from PIL import Image

SRC = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\girl04\src"
OUT = r"D:\Workspace\AIBOX\desk-companion\dist\pet-packs\04_pet-pack"
PREVIEW = r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\girl04\out"

OUT_W, OUT_H = 440, 352
BOTTOM_MARGIN = 0.09
MAX_CONTENT_H = 0.86
BG_THRESHOLD = 240
MS = 160

JOBS = [
    ("call.png", "call.gif"),
    ("confirm.png", "confirm.gif"),
    ("success.png", "success.gif"),
    ("alert.png", "alert.gif"),
    ("delivery.png", "delivery.gif"),
    ("build.png", "build.gif"),
    ("happy_4.png", "happy_4.gif"),
    ("coding_4.png", "coding_4.gif"),
    ("coding_5.png", "coding_5.gif"),
    ("idle_4.png", "idle_4.gif"),
    ("idle_5.png", "idle_5.gif"),
    ("call_2.png", "call_2.gif"),
    ("water_2.png", "water_2.gif"),
    ("alert_2.png", "alert_2.gif"),
    ("celebrate_2.png", "celebrate_2.gif"),
    ("offwork_4.png", "offwork_4.gif"),
]


def load_rgb(path):
    im = Image.open(path)
    if im.mode in ("RGBA", "LA", "P"):
        im = im.convert("RGBA")
        white = Image.new("RGBA", im.size, (255, 255, 255, 255))
        im = Image.alpha_composite(white, im)
    return im.convert("RGB")


def content_mask(im):
    return im.convert("L").point(lambda v: 0 if v >= BG_THRESHOLD else 255)


def find_split(mask, axis):
    w, h = mask.size
    proj = [0] * (h if axis == "y" else w)
    px = mask.load()
    if axis == "y":
        for y in range(h):
            proj[y] = sum(1 for x in range(0, w, 2) if px[x, y])
    else:
        for x in range(w):
            proj[x] = sum(1 for y in range(0, h, 2) if px[x, y])
    mid = len(proj) // 2
    span = len(proj) // 4
    y = mid
    while y >= mid - span and proj[y] == 0:
        y -= 1
    start = y + 1
    y = mid
    while y < mid + span and proj[y] == 0:
        y += 1
    end = y - 1
    if end - start <= 0:
        return mid, mid
    return start, end


def crop_content(cell, pad_ratio=0.02):
    bbox = content_mask(cell).getbbox()
    if bbox is None:
        return cell
    x0, y0, x1, y1 = bbox
    pad = int(max(cell.size) * pad_ratio)
    x0 = max(0, x0 - pad)
    y0 = max(0, y0 - pad)
    x1 = min(cell.size[0], x1 + pad)
    y1 = min(cell.size[1], y1 + pad)
    return cell.crop((x0, y0, x1, y1))


def build_frames(sheet_path):
    im = load_rgb(sheet_path)
    mask = content_mask(im)
    w, h = im.size
    gx0, gx1 = find_split(mask, "x")
    gy0, gy1 = find_split(mask, "y")
    xs = [0, (gx0 + gx1) // 2 + 1, w]
    ys = [0, (gy0 + gy1) // 2 + 1, h]
    cells = []
    for r in range(2):
        for c in range(2):
            cells.append(im.crop((xs[c], ys[r], xs[c + 1], ys[r + 1])))
    crops = [crop_content(c) for c in cells]
    scale = min(
        min((OUT_W * 0.94) / c.size[0], (OUT_H * MAX_CONTENT_H) / c.size[1])
        for c in crops
    )
    frames = []
    for c in crops:
        nw, nh = max(1, round(c.size[0] * scale)), max(1, round(c.size[1] * scale))
        small = c.resize((nw, nh), Image.Resampling.LANCZOS)
        canvas = Image.new("RGB", (OUT_W, OUT_H), (255, 255, 255))
        x = (OUT_W - nw) // 2
        y = OUT_H - int(OUT_H * BOTTOM_MARGIN) - nh
        canvas.paste(small, (x, max(0, y)))
        frames.append(canvas)
    return frames


def main():
    os.makedirs(OUT, exist_ok=True)
    os.makedirs(PREVIEW, exist_ok=True)
    sheets = sorted(
        f for f in os.listdir(SRC)
        if f.lower().endswith(".png") and f.lower() != "ref.png"
    )
    for sheet in sheets:
        stem = os.path.splitext(sheet)[0]
        gif = stem + ".gif"
        frames = build_frames(os.path.join(SRC, sheet))
        q = [f.quantize(colors=256, method=Image.Quantize.MEDIANCUT,
                        dither=Image.Dither.NONE) for f in frames]
        gif_path = os.path.join(OUT, gif)
        q[0].save(gif_path, save_all=True, append_images=q[1:],
                  duration=MS, loop=0, optimize=False)
        prev = Image.new("RGB", (2 * OUT_W, 2 * OUT_H), (255, 255, 255))
        for i, f in enumerate(frames):
            prev.paste(f, ((i % 2) * OUT_W, (i // 2) * OUT_H))
        prev.save(os.path.join(PREVIEW, stem + "_frames.png"))
        print(f"{gif}: {len(frames)} frames, {os.path.getsize(gif_path)} bytes")


if __name__ == "__main__":
    main()

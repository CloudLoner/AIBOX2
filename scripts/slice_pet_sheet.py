"""Slice an AI-drawn sprite sheet into a spec-compliant AIBOX pet GIF.

Follows PET_PACK_SPEC.md: 220x176, pure white background, 4~16 frames,
80~160 ms per frame, loop=0, character bottom-aligned with ~9% bottom margin.

Usage:
    python slice_pet_sheet.py <sheet.png> <out.gif> [--cols 2] [--rows 2]
                              [--order 0,1,2,1,0,1,2,3] [--ms 110] [--name coding_1]
"""
import argparse
import os

from PIL import Image

OUT_W, OUT_H = 220, 176
BOTTOM_MARGIN = 0.09          # spec: 8~10% left for the speech bubble
MAX_CONTENT_H = 0.86          # spec: character 75~88% of the frame height
BG_THRESHOLD = 240            # pixels brighter than this on every channel = background


def load_rgb(path):
    im = Image.open(path)
    if im.mode in ("RGBA", "LA", "P"):
        im = im.convert("RGBA")
        white = Image.new("RGBA", im.size, (255, 255, 255, 255))
        im = Image.alpha_composite(white, im)
    return im.convert("RGB")


def content_mask(im):
    gray = im.convert("L")
    return gray.point(lambda v: 0 if v >= BG_THRESHOLD else 255)


def find_split(mask, axis):
    """Widest empty band around the middle -> (start, end) of the gutter."""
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
    best, best_len = mid, 0
    y = mid
    while y >= mid - span and proj[y] == 0:
        y -= 1
    start = y + 1
    y = mid
    while y < mid + span and proj[y] == 0:
        y += 1
    end = y - 1
    best_len = end - start + 1
    if best_len <= 0:
        return mid, mid
    return start, end


def split_cells(im, cols, rows):
    mask = content_mask(im)
    w, h = im.size
    gy0, gy1 = find_split(mask, "y")
    gx0, gx1 = find_split(mask, "x")
    xs = [0] + [(gx0 + gx1) // 2 + 1, w] if cols == 2 else [round(i * w / cols) for i in range(cols + 1)]
    ys = [0] + [(gy0 + gy1) // 2 + 1, h] if rows == 2 else [round(i * h / rows) for i in range(rows + 1)]
    cells = []
    for r in range(rows):
        for c in range(cols):
            cells.append(im.crop((xs[c], ys[r], xs[c + 1], ys[r + 1])))
    return cells, (gx0, gx1, gy0, gy1)


def crop_content(cell, pad_ratio=0.02):
    bbox = content_mask(cell).getbbox()
    if bbox is None:
        return cell, (0, 0, cell.size[0], cell.size[1])
    x0, y0, x1, y1 = bbox
    pad = int(max(cell.size) * pad_ratio)
    x0 = max(0, x0 - pad)
    y0 = max(0, y0 - pad)
    x1 = min(cell.size[0], x1 + pad)
    y1 = min(cell.size[1], y1 + pad)
    return cell.crop((x0, y0, x1, y1)), (x0, y0, x1, y1)


def build_frames(sheet_path, cols, rows, order):
    im = load_rgb(sheet_path)
    cells, gutters = split_cells(im, cols, rows)
    crops = [crop_content(c)[0] for c in cells]
    # One common scale for every frame so the character never changes size
    scale = min(
        min((OUT_W * 0.94) / c.size[0], (OUT_H * MAX_CONTENT_H) / c.size[1])
        for c in crops
    )
    frames = []
    for idx in order:
        c = crops[idx]
        nw, nh = max(1, round(c.size[0] * scale)), max(1, round(c.size[1] * scale))
        small = c.resize((nw, nh), Image.Resampling.LANCZOS)
        canvas = Image.new("RGB", (OUT_W, OUT_H), (255, 255, 255))
        x = (OUT_W - nw) // 2
        y = OUT_H - int(OUT_H * BOTTOM_MARGIN) - nh
        canvas.paste(small, (x, max(0, y)))
        frames.append(canvas)
    return frames, gutters, scale


def save_gif(frames, path, durations):
    q = [f.quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
         for f in frames]
    q[0].save(path, save_all=True, append_images=q[1:], duration=durations, loop=0, optimize=False)
    return os.path.getsize(path)


def save_sheet(frames, path, cols=4):
    rows = (len(frames) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * OUT_W, rows * OUT_H), (255, 255, 255))
    for i, f in enumerate(frames):
        sheet.paste(f, ((i % cols) * OUT_W, (i // cols) * OUT_H))
    sheet.save(path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sheet")
    ap.add_argument("out")
    ap.add_argument("--cols", type=int, default=2)
    ap.add_argument("--rows", type=int, default=2)
    ap.add_argument("--order", default="0,1,2,3")
    ap.add_argument("--ms", type=int, default=120)
    ap.add_argument("--hold-last", type=int, default=0,
                    help="extra ms for the last frame of the loop")
    args = ap.parse_args()

    order = [int(x) for x in args.order.split(",")]
    frames, gutters, scale = build_frames(args.sheet, args.cols, args.rows, order)
    durations = [args.ms] * len(frames)
    if args.hold_last:
        durations[-1] += args.hold_last
    size = save_gif(frames, args.out, durations)
    sheet_out = os.path.splitext(args.out)[0] + "_frames.png"
    save_sheet(frames, sheet_out)
    print(f"gutters(x0,x1,y0,y1)={gutters} scale={scale:.4f}")
    print(f"Saved {args.out}: {len(frames)} frames, {durations}, {size} bytes")
    print(f"Saved {sheet_out}")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""
把 2x2 四帧序列图切帧、对齐、缩放合成为 AIBOX 规范的 GIF 动图。

规范：440x352 (5:4)、纯白底 #FFFFFF、4 帧、160ms/帧、循环播放。
用法：
    python sheet_to_gif.py <sheet.png> <out.gif>
    python sheet_to_gif.py <sheet.png> <out.gif> --order TL TR BL BR

说明：
- 默认帧序 左上→右上→左下→右下（可用 --order 指定，字母 T/B/L/R）。
- 每帧按非白像素包围盒做重心对齐，保证四帧角色不抖动、底部基准线一致。
- 角色等比缩放，目标高度为画布的 84%，底部基准线在画布 90% 处，
  给底部对话气泡留出余量；整体水平居中。
"""
import sys
import argparse
from PIL import Image, ImageChops

CANVAS_W, CANVAS_H = 440, 352
FRAME_MS = 160
CHAR_RATIO = 0.84   # 角色高度占画布比例
BASELINE = 0.90     # 角色底部基准线位置
WHITE = (255, 255, 255)
BORDER_TOL = 12     # 边缘留白像素


def content_bbox(im):
    """返回非白内容的包围盒 (l, t, r, b)，全白返回 None。"""
    bg = Image.new("RGB", im.size, WHITE)
    diff = ImageChops.difference(im.convert("RGB"), bg)
    gray = diff.convert("L").point(lambda p: 255 if p > 12 else 0)
    return gray.getbbox()


def align_frames(crops):
    """对四帧做统一坐标系的重心对齐，避免抖动。"""
    boxes = [content_bbox(c) for c in crops]
    boxes = [b if b else (0, 0, c.width, c.height) for b, c in zip(boxes, crops)]

    # 联合包围盒：所有帧共用同一缩放与位移，保证角色不跳
    ux0 = min(b[0] for b in boxes)
    uy0 = min(b[1] for b in boxes)
    ux1 = max(b[2] for b in boxes)
    uy1 = max(b[3] for b in boxes)
    union_h = max(1, uy1 - uy0)
    union_w = max(1, ux1 - ux0)

    target_h = int(CANVAS_H * CHAR_RATIO)
    scale = target_h / union_h
    target_w = int(union_w * scale)

    # 防溢出：若等比后超出画布，整体再缩一点
    if target_w > CANVAS_W - BORDER_TOL * 2:
        scale *= (CANVAS_W - BORDER_TOL * 2) / target_w
        target_w = int(union_w * scale)
        target_h = int(union_h * scale)

    offset_x = (CANVAS_W - target_w) // 2
    offset_y = int(CANVAS_H * BASELINE) - target_h

    out = []
    for crop, b in zip(crops, boxes):
        tile = crop.crop(b)
        tw = max(1, int(tile.width * scale))
        th = max(1, int(tile.height * scale))
        tile = tile.resize((tw, th), Image.LANCZOS)
        px = offset_x + int((b[0] - ux0) * scale)
        py = offset_y + int((b[1] - uy0) * scale)
        px = max(0, min(px, CANVAS_W - tw))
        py = max(0, min(py, CANVAS_H - th))
        canvas = Image.new("RGB", (CANVAS_W, CANVAS_H), WHITE)
        canvas.paste(tile, (px, py))
        out.append(canvas)
    return out


QUAD = {
    "TL": (0, 0), "TR": (1, 0), "BL": (0, 1), "BR": (1, 1),
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sheet")
    ap.add_argument("out")
    ap.add_argument("--order", default="TL,TR,BL,BR")
    args = ap.parse_args()

    im = Image.open(args.sheet).convert("RGB")
    w, h = im.size
    half_w, half_h = w // 2, h // 2
    tiles = {
        "TL": im.crop((0, 0, half_w, half_h)),
        "TR": im.crop((half_w, 0, w, half_h)),
        "BL": im.crop((0, half_h, half_w, h)),
        "BR": im.crop((half_w, half_h, w, h)),
    }
    order = [s.strip().upper() for s in args.order.split(",")]
    crops = [tiles[k] for k in order]
    frames = align_frames(crops)
    frames[0].save(
        args.out, save_all=True, append_images=frames[1:],
        duration=FRAME_MS, loop=0, disposal=2, optimize=False,
    )
    print(f"saved {args.out}  size={frames[0].size}  frames={len(frames)}  {FRAME_MS}ms")


if __name__ == "__main__":
    main()

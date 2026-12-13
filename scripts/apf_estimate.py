# -*- coding: utf-8 -*-
"""Estimate on-device APF size by replicating pc-agent pet_importer.cpp logic.

Frame pipeline: crop union non-white bbox -> fit into 220x192 -> RGB565 ->
PackBits RLE. Reports per-pack GIF vs estimated APF bytes.
"""
import os, glob, sys, io
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import doubao_build as B

KW, KH = 220, 192
BG_THR = 244
WHITE565 = 0xFFFF


def rgb565(r, g, b):
    if r >= 246 and g >= 246 and b >= 246:
        return WHITE565
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def rle565(px):
    out = bytearray()
    i, n = 0, len(px)
    while i < n:
        run = 1
        while i + run < n and run < 128 and px[i + run] == px[i]:
            run += 1
        if run >= 3:
            out.append(0x80 | (run - 1))
            out += px[i].to_bytes(2, "little")
            i += run
        else:
            start = i
            lit = 0
            while i < n and lit < 128:
                if i + 2 < n and px[i] == px[i + 1] == px[i + 2]:
                    break
                i += 1
                lit += 1
            if lit == 0:
                lit, i = 1, i + 1
            out.append(lit - 1)
            for k in range(lit):
                out += px[start + k].to_bytes(2, "little")
    return bytes(out)


def union_bbox(frames):
    minx, miny, maxx, maxy = KW, KH, -1, -1
    for f in frames:
        g = f.convert("RGB")
        w, h = g.size
        px = g.load()
        for y in range(h):
            for x in range(0, w, 2):
                r, gg, b = px[x, y]
                if r < BG_THR or gg < BG_THR or b < BG_THR:
                    minx, maxx = min(minx, x), max(maxx, x)
                    miny, maxy = min(miny, y), max(maxy, y)
    if maxx <= minx:
        return None
    return minx, miny, maxx + 1, maxy + 1


def fit_crop(im, bbox):
    if bbox is None:
        return im
    x0, y0, x1, y1 = bbox
    bw, bh = x1 - x0, y1 - y0
    padx = max(2, bw // 40)
    pady = max(2, bh // 40)
    x0 = max(0, x0 - padx); y0 = max(0, y0 - pady)
    x1 = min(im.size[0], x1 + 1 + padx); y1 = min(im.size[1], y1 + 1 + pady)
    return im.crop((x0, y0, x1, y1))


def apf_bytes(frames):
    bbox = union_bbox(frames)
    rle_total = 0
    for f in frames:
        crop = fit_crop(f, bbox)
        scale = min(KW / crop.size[0], KH / crop.size[1])
        dw, dh = max(1, round(crop.size[0] * scale)), max(1, round(crop.size[1] * scale))
        canvas = Image.new("RGB", (KW, KH), (255, 255, 255))
        rs = crop.resize((dw, dh), Image.Resampling.LANCZOS)
        canvas.paste(rs, ((KW - dw) // 2, (KH - dh) // 2))
        px = [rgb565(*c) for c in canvas.getdata()]
        rle_total += len(rle565(px))
    # header: APF1(4)+w(2)+h(2)+frames(2)+flags(2); per frame delay(2)+len(4)
    header = 4 + 2 + 2 + 2 + 2
    per_frame_meta = len(frames) * (2 + 4)
    return header + per_frame_meta + rle_total


def pack(src_dir, label):
    files = sorted(glob.glob(os.path.join(src_dir, "*.png")))
    files = [f for f in files if os.path.basename(f) not in ("ref.png", "master.png")]
    gif_dir = B.OUT
    apf_total = gif_total = 0
    apf_sizes, gif_sizes = [], []
    for f in files:
        stem = os.path.splitext(os.path.basename(f))[0]
        frames = B.build_frames(f)
        apf_total += apf_bytes(frames)
        apf_sizes.append(apf_total)
        gpath = os.path.join(gif_dir, stem + ".gif")
        if os.path.exists(gpath):
            gif_total += os.path.getsize(gpath)
            gif_sizes.append(os.path.getsize(gpath))
    n = len(files)
    print(f"{label:12} n={n:3}")
    if gif_sizes:
        print(f"  GIF  total={gif_total/1024/1024:5.2f}MB  avg={gif_total/n/1024:6.1f}KB")
    print(f"  APF  total={apf_total/1024/1024:5.2f}MB  avg={apf_total/n/1024:6.1f}KB")
    print(f"  RLE  ratio GIF/APF = {gif_total/apf_total:4.2f}x")


if __name__ == "__main__":
    pack(r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\girl04\src", "04")
    pack(r"D:\Workspace\AIBOX\desk-companion\pet-pack-v2\doubao\src", "07")

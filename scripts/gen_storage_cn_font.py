#!/usr/bin/env python3
"""
Generate full GB2312 Simplified Chinese (6,763 Hanzi + ASCII + full-width punctuation)
4-bit anti-aliased binary fonts (CNF1 format) for AIBOX /storage FATFS -> 8MB PSRAM.
Uses Windows GDI 4x supersampling (Microsoft YaHei) for silky Apple-like rendering.
"""
import ctypes
from ctypes import wintypes
import os
import struct
import sys

gdi32 = ctypes.windll.gdi32
user32 = ctypes.windll.user32

GGO_GRAY8_BITMAP = 6
DEFAULT_CHARSET = 1
OUT_TT_PRECIS = 4
CLIP_DEFAULT_PRECIS = 0
ANTIALIASED_QUALITY = 4
DEFAULT_PITCH = 0
FW_SEMIBOLD = 600
FW_BOLD = 700


class FIXED(ctypes.Structure):
    _fields_ = [("fract", wintypes.WORD), ("value", ctypes.c_short)]


class MAT2(ctypes.Structure):
    _fields_ = [("eM11", FIXED), ("eM12", FIXED), ("eM21", FIXED), ("eM22", FIXED)]


class POINT(ctypes.Structure):
    _fields_ = [("x", wintypes.LONG), ("y", wintypes.LONG)]


class GLYPHMETRICS(ctypes.Structure):
    _fields_ = [
        ("gmBlackBoxX", wintypes.UINT),
        ("gmBlackBoxY", wintypes.UINT),
        ("gmptGlyphOrigin", POINT),
        ("gmCellIncX", ctypes.c_short),
        ("gmCellIncY", ctypes.c_short),
    ]


class TEXTMETRICW(ctypes.Structure):
    _fields_ = [
        ("tmHeight", wintypes.LONG),
        ("tmAscent", wintypes.LONG),
        ("tmDescent", wintypes.LONG),
        ("tmInternalLeading", wintypes.LONG),
        ("tmExternalLeading", wintypes.LONG),
        ("tmAveCharWidth", wintypes.LONG),
        ("tmMaxCharWidth", wintypes.LONG),
        ("tmWeight", wintypes.LONG),
        ("tmOverhang", wintypes.LONG),
        ("tmDigitizedAspectX", wintypes.LONG),
        ("tmDigitizedAspectY", wintypes.LONG),
        ("tmFirstChar", wintypes.WCHAR),
        ("tmLastChar", wintypes.WCHAR),
        ("tmDefaultChar", wintypes.WCHAR),
        ("tmBreakChar", wintypes.WCHAR),
        ("tmItalic", wintypes.BYTE),
        ("tmUnderlined", wintypes.BYTE),
        ("tmStruckOut", wintypes.BYTE),
        ("tmPitchAndFamily", wintypes.BYTE),
        ("tmCharSet", wintypes.BYTE),
    ]


def collect_gb2312_chars() -> list[int]:
    chars = set(range(0x20, 0x7F))
    # Full-width punctuation & symbols
    extra = "°·—…‘’“”《》〈〉「」『』【】（）！？，。：；、￥％＋－×÷＝～｜℃℉★☆●○◆◇■□▲△▼▽✓✗"
    for c in extra:
        chars.add(ord(c))
    # All GB2312 Level-1 & Level-2 Hanzi (zones 16..87, 6,763 Chinese characters!)
    for b1 in range(0xB0, 0xF8):
        for b2 in range(0xA1, 0xFF):
            try:
                ch = bytes([b1, b2]).decode("gb2312")
                if len(ch) == 1:
                    chars.add(ord(ch))
            except UnicodeDecodeError:
                pass
    return sorted(chars)


def build_cnf1(out_path: str, face: str, px_size: int, weight: int, chars: list[int], supersample: int = 4):
    S = supersample
    hi_px = px_size * S
    hdc = gdi32.CreateCompatibleDC(None)
    hfont = gdi32.CreateFontW(
        -hi_px, 0, 0, 0, weight, 0, 0, 0,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH, face,
    )
    old_font = gdi32.SelectObject(hdc, hfont)

    tm = TEXTMETRICW()
    gdi32.GetTextMetricsW(hdc, ctypes.byref(tm))
    line_height = max(1, (tm.tmHeight + S - 1) // S)
    base_line = max(0, (tm.tmDescent + S // 2) // S)

    mat = MAT2(FIXED(0, 1), FIXED(0, 0), FIXED(0, 0), FIXED(0, 1))
    gm = GLYPHMETRICS()

    entries = []
    bitmap_blob = bytearray()
    buf_cache = ctypes.create_string_buffer(8192)

    for cp in chars:
        sz = gdi32.GetGlyphOutlineW(hdc, cp, GGO_GRAY8_BITMAP, ctypes.byref(gm), 0, None, ctypes.byref(mat))
        if sz == 0xFFFFFFFF:
            continue

        adv_w = max(1, int(round((gm.gmCellIncX / S) * 16.0)))
        if sz == 0 or gm.gmBlackBoxX == 0 or gm.gmBlackBoxY == 0:
            entries.append((cp, len(bitmap_blob), adv_w, 0, 0, 0, 0))
            continue

        if sz > len(buf_cache):
            buf_cache = ctypes.create_string_buffer(sz)
        gdi32.GetGlyphOutlineW(hdc, cp, GGO_GRAY8_BITMAP, ctypes.byref(gm), sz, buf_cache, ctypes.byref(mat))
        raw = buf_cache.raw[:sz]

        hw = gm.gmBlackBoxX
        hh = gm.gmBlackBoxY
        hstride = (hw + 3) & ~3
        hx0 = gm.gmptGlyphOrigin.x
        hy_top = gm.gmptGlyphOrigin.y

        x0 = hx0 // S
        x1 = (hx0 + hw + S - 1) // S
        y_top = (hy_top + S - 1) // S
        y_bot = (hy_top - hh) // S
        w = max(1, x1 - x0)
        h = max(1, y_top - y_bot)

        pixels = bytearray(w * h)
        s2 = S * S
        for py in range(h):
            hy_base = (y_top - py) * S
            for px in range(w):
                hx_base = (x0 + px) * S
                acc = 0
                for sy in range(S):
                    ry = hy_top - (hy_base - sy)
                    if 0 <= ry < hh:
                        row_off = ry * hstride
                        for sx in range(S):
                            rx = (hx_base + sx) - hx0
                            if 0 <= rx < hw:
                                acc += raw[row_off + rx]
                norm = acc / (64.0 * s2)
                if norm > 0.0:
                    v = min(15, int(round((norm ** 0.85) * 15.0)))
                else:
                    v = 0
                pixels[py * w + px] = v

        b_ofs = len(bitmap_blob)
        for i in range(0, len(pixels), 2):
            hi = pixels[i]
            lo = pixels[i + 1] if (i + 1) < len(pixels) else 0
            bitmap_blob.append((hi << 4) | lo)

        ofs_x = max(-128, min(127, x0))
        ofs_y = max(-128, min(127, y_bot))
        entries.append((cp, b_ofs, adv_w, w, h, ofs_x, ofs_y))

    gdi32.SelectObject(hdc, old_font)
    gdi32.DeleteObject(hfont)
    gdi32.DeleteDC(hdc)

    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "wb") as f:
        # Header: 16 bytes
        f.write(b"CNF1")
        f.write(struct.pack("<HHHHI", line_height, base_line, len(entries), 0, len(bitmap_blob)))
        # Index table: 16 bytes per glyph
        for (cp, b_ofs, adv_w, w, h, ox, oy) in entries:
            f.write(struct.pack("<IIHBBbbH", cp, b_ofs, adv_w, w, h, ox, oy, 0))
        # Raw 4bpp bitmap blob
        f.write(bitmap_blob)

    print(f"Generated {out_path}: {len(entries)} glyphs, {os.path.getsize(out_path)/1024:.1f} KB (lh={line_height}, bl={base_line})")


def main():
    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_dir = os.path.join(repo_root, "desk-companion", "dist", "fonts")
    chars = collect_gb2312_chars()
    print(f"Total target glyphs: {len(chars)}")
    build_cnf1(os.path.join(out_dir, "cn14.bin"), "Microsoft YaHei", 14, FW_SEMIBOLD, chars, supersample=4)
    build_cnf1(os.path.join(out_dir, "cn16.bin"), "Microsoft YaHei", 17, FW_BOLD, chars, supersample=4)


if __name__ == "__main__":
    main()

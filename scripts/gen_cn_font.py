#!/usr/bin/env python3
"""
Generate LVGL 9 native 4-bit anti-aliased Chinese + Symbol + Giant Number C fonts
directly via Windows GDI GetGlyphOutlineW (zero third-party Python dependencies).
"""
import ctypes
from ctypes import wintypes
import os
import sys

gdi32 = ctypes.windll.gdi32
user32 = ctypes.windll.user32

GGO_GRAY8_BITMAP = 6
DEFAULT_CHARSET = 1
OUT_TT_PRECIS = 4
CLIP_DEFAULT_PRECIS = 0
ANTIALIASED_QUALITY = 4
DEFAULT_PITCH = 0
FW_NORMAL = 400
FW_MEDIUM = 500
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


gdi32.CreateCompatibleDC.argtypes = [wintypes.HDC]
gdi32.CreateCompatibleDC.restype = wintypes.HDC
gdi32.DeleteDC.argtypes = [wintypes.HDC]
gdi32.CreateFontW.argtypes = [
    ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
    wintypes.DWORD, wintypes.DWORD, wintypes.DWORD, wintypes.DWORD,
    wintypes.DWORD, wintypes.DWORD, wintypes.DWORD, wintypes.DWORD,
    wintypes.LPCWSTR,
]
gdi32.CreateFontW.restype = wintypes.HFONT
gdi32.SelectObject.argtypes = [wintypes.HDC, wintypes.HGDIOBJ]
gdi32.SelectObject.restype = wintypes.HGDIOBJ
gdi32.DeleteObject.argtypes = [wintypes.HGDIOBJ]
gdi32.GetTextMetricsW.argtypes = [wintypes.HDC, ctypes.POINTER(TEXTMETRICW)]
gdi32.GetGlyphOutlineW.argtypes = [
    wintypes.HDC, wintypes.UINT, wintypes.UINT,
    ctypes.POINTER(GLYPHMETRICS), wintypes.DWORD, ctypes.c_void_p,
    ctypes.POINTER(MAT2),
]
gdi32.GetGlyphOutlineW.restype = wintypes.DWORD

IDENTITY = MAT2(FIXED(0, 1), FIXED(0, 0), FIXED(0, 0), FIXED(0, 1))

# Complete UI Chinese + Symbol character set
CN_CHARS = (
    "°·↑↓›—…"
    "周日一二三四五六七八九十百千万"
    "年月日时分秒今天明昨晚早午夜"
    "综合桌面主页时钟天气监控番茄钟设置关于"
    "晴多云阴少雾霾雨小中大暴雨雷阵雪冰雹风微强"
    "体感温度湿度风速最高最低空气质量优良好轻度"
    "上海北京深圳广州杭州成都南京武汉西安苏州重庆天津青岛厦门长沙郑州合肥福州"
    "处理器内存网络下载上传速度已连接未连接等待主机离线在线"
    "专注休息开始暂停继续重置完成倒计时下班距离已下班剩余小时分钟"
    "主题风格天空玻璃暖阳晨曦冰川清霜"
    "屏幕亮度自动旋转横屏竖屏开机首页默认时长设备信息版本固件角度"
    "开启关闭返回确认切换提示通知来电会议中静音飞书"
    "状况系统电脑相对晴朗实时历史曲线按键主页电量剩余工作进度"
    "该啦连续起身生活动喝口水远眺快记得提交代码整理知道健久坐护眼任意还有了"
    "界薄降阴转阵雷冰冻寒暖凉热风向级空气优良好差刷新同步断开重连成功失败错误警告"
)


def collect_ui_source_chars(repo_root: str) -> set[str]:
    import re
    found = set()
    ui_dir = os.path.join(repo_root, "firmware", "base", "components", "ui")
    scan_files = [
        os.path.join(ui_dir, "ui.c"),
        os.path.join(ui_dir, "ui_apps.c"),
        os.path.join(repo_root, "desk-companion", "pc-agent", "src", "main.cpp"),
    ]
    for fpath in scan_files:
        if not os.path.exists(fpath):
            continue
        txt = open(fpath, encoding="utf-8").read()
        txt = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
        txt = re.sub(r"//.*", "", txt)
        for m in re.finditer(r'"([^"\\]*(?:\\.[^"\\]*)*)"', txt):
            for ch in m.group(1):
                if ord(ch) >= 0x80:
                    found.add(ch)
    return found


def render_font_c(font_name: str, face: str, px_size: int, weight: int, chars: list[int], fallback: str | None, supersample: int = 4) -> str:
    """Render via Windows GDI at (px_size * supersample) and box-downsample for silky macOS/iOS-like AA."""
    S = max(1, supersample)
    hi_px = px_size * S

    hdc = gdi32.CreateCompatibleDC(None)
    hfont = gdi32.CreateFontW(
        -hi_px, 0, 0, 0, weight, 0, 0, 0,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH, face,
    )
    old = gdi32.SelectObject(hdc, hfont)

    tm = TEXTMETRICW()
    gdi32.GetTextMetricsW(hdc, ctypes.byref(tm))
    line_height = max(1, (int(tm.tmHeight) + S - 1) // S)
    base_line = max(0, (int(tm.tmDescent) + S // 2) // S)

    bitmap_bytes = bytearray()
    glyph_dscs = [
        (0, 0, 0, 0, 0, 0)  # glyph_id 0 reserved by LVGL
    ]

    valid_chars = []
    for cp in sorted(set(chars)):
        gm = GLYPHMETRICS()
        sz = gdi32.GetGlyphOutlineW(hdc, cp, GGO_GRAY8_BITMAP, ctypes.byref(gm), 0, None, ctypes.byref(IDENTITY))
        if sz == 0xFFFFFFFF:
            continue

        # 4-bit fractional advance width in LVGL (1/16 px)
        adv_w = max(0, (int(gm.gmCellIncX) * 16 + S // 2) // S)
        if sz == 0 or gm.gmBlackBoxX == 0 or gm.gmBlackBoxY == 0:
            glyph_dscs.append((len(bitmap_bytes), adv_w, 0, 0, 0, 0))
            valid_chars.append(cp)
            continue

        raw = (ctypes.c_ubyte * sz)()
        ret = gdi32.GetGlyphOutlineW(hdc, cp, GGO_GRAY8_BITMAP, ctypes.byref(gm), sz, raw, ctypes.byref(IDENTITY))
        if ret == 0xFFFFFFFF:
            continue

        hi_w = int(gm.gmBlackBoxX)
        hi_h = int(gm.gmBlackBoxY)
        stride = (hi_w + 3) & ~3

        # Align high-res box onto S-pixel grid relative to origin
        hi_x0 = int(gm.gmptGlyphOrigin.x)
        hi_y_top = int(gm.gmptGlyphOrigin.y)
        hi_y_bot = hi_y_top - hi_h

        x0 = hi_x0 // S
        x1 = (hi_x0 + hi_w + S - 1) // S
        y_bot = hi_y_bot // S
        y_top = (hi_y_top + S - 1) // S

        w = max(1, x1 - x0)
        h = max(1, y_top - y_bot)
        ofs_x = x0
        ofs_y = y_bot

        b_idx = len(bitmap_bytes)
        nibbles = []
        max_sum = 64 * S * S
        for y in range(h):
            # y=0 corresponds to y_top (highest), going down
            cur_hi_top = (y_top - y) * S
            for x in range(w):
                cur_hi_left = (x0 + x) * S
                acc = 0
                for sy in range(S):
                    gy = hi_y_top - (cur_hi_top - sy)
                    if 0 <= gy < hi_h:
                        row_off = gy * stride
                        for sx in range(S):
                            gx = (cur_hi_left + sx) - hi_x0
                            if 0 <= gx < hi_w:
                                acc += raw[row_off + gx]
                # Slight gamma boost (0.85) so strokes look crisp and full on IPS LCD
                if acc == 0:
                    q = 0
                else:
                    norm = acc / max_sum
                    q = int(round((norm ** 0.85) * 15.0))
                    if q > 15:
                        q = 15
                nibbles.append(q)

        if len(nibbles) % 2 == 1:
            nibbles.append(0)
        for i in range(0, len(nibbles), 2):
            bitmap_bytes.append((nibbles[i] << 4) | nibbles[i + 1])

        glyph_dscs.append((b_idx, adv_w, w, h, ofs_x, ofs_y))
        valid_chars.append(cp)

    gdi32.SelectObject(hdc, old)
    gdi32.DeleteObject(hfont)
    gdi32.DeleteDC(hdc)

    # Split into contiguous ASCII cmap + sparse Unicode cmap
    ascii_cps = [c for c in valid_chars if 0x20 <= c <= 0x7E]
    uni_cps = [c for c in valid_chars if c > 0x7E]

    cmaps_code = []
    uni_list_code = ""
    gid_cursor = 1

    if ascii_cps and ascii_cps == list(range(ascii_cps[0], ascii_cps[-1] + 1)):
        cmaps_code.append(f"""    {{
        .range_start = {ascii_cps[0]}, .range_length = {len(ascii_cps)}, .glyph_id_start = {gid_cursor},
        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY
    }}""")
        gid_cursor += len(ascii_cps)
    elif ascii_cps:
        uni_cps = ascii_cps + uni_cps

    if uni_cps:
        r_start = uni_cps[0]
        r_len = uni_cps[-1] - r_start + 1
        assert r_len <= 65535, f"Unicode range too wide: {r_len}"
        offsets = [c - r_start for c in uni_cps]
        lines = []
        for i in range(0, len(offsets), 12):
            lines.append("    " + ", ".join(f"0x{o:04x}" for o in offsets[i:i + 12]))
        uni_list_code = f"static const uint16_t {font_name}_uni_list[] = {{\n" + ",\n".join(lines) + "\n};\n"
        cmaps_code.append(f"""    {{
        .range_start = 0x{r_start:04x}, .range_length = {r_len}, .glyph_id_start = {gid_cursor},
        .unicode_list = {font_name}_uni_list, .glyph_id_ofs_list = NULL, .list_length = {len(offsets)}, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY
    }}""")

    # Format bitmap
    bm_lines = []
    for i in range(0, len(bitmap_bytes), 16):
        bm_lines.append("    " + ", ".join(f"0x{b:02x}" for b in bitmap_bytes[i:i + 16]))

    # Format glyph_dsc
    gd_lines = []
    for (b_idx, adv_w, w, h, ox, oy) in glyph_dscs:
        gd_lines.append(
            f"    {{.bitmap_index = {b_idx}, .adv_w = {adv_w}, .box_w = {w}, .box_h = {h}, .ofs_x = {ox}, .ofs_y = {oy}}}"
        )

    fb_line = f"    .fallback = &{fallback},\n" if fallback else ""

    return f"""/* Auto-generated font: {font_name} ({face} {px_size}px, {len(valid_chars)} glyphs, {len(bitmap_bytes)} bytes) */
static LV_ATTRIBUTE_LARGE_CONST const uint8_t {font_name}_bitmap[] = {{
{",\n".join(bm_lines)}
}};

static const lv_font_fmt_txt_glyph_dsc_t {font_name}_glyph_dsc[] = {{
{",\n".join(gd_lines)}
}};

{uni_list_code}static const lv_font_fmt_txt_cmap_t {font_name}_cmaps[] = {{
{",\n".join(cmaps_code)}
}};

static const lv_font_fmt_txt_dsc_t {font_name}_dsc = {{
    .glyph_bitmap = {font_name}_bitmap,
    .glyph_dsc = {font_name}_glyph_dsc,
    .cmaps = {font_name}_cmaps,
    .kern_dsc = NULL,
    .kern_scale = 0,
    .cmap_num = {len(cmaps_code)},
    .bpp = 4,
    .kern_classes = 0,
    .bitmap_format = 0,
}};

const lv_font_t {font_name} = {{
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = {line_height},
    .base_line = {base_line},
    .subpx = LV_FONT_SUBPX_NONE,
    .underline_position = -1,
    .underline_thickness = 1,
    .dsc = &{font_name}_dsc,
{fb_line}}};
"""


def main():
    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ascii_all = list(range(0x20, 0x7F))
    src_chars = collect_ui_source_chars(repo_root)
    cn_all = sorted({ord(c) for c in CN_CHARS} | {ord(c) for c in src_chars})
    num_chars = [ord(c) for c in "0123456789:-°% "]

    out_c = os.path.join(repo_root, "firmware", "base", "components", "ui", "ui_font_cn.c")

    parts = [
        '#include "lvgl.h"\n#include "ui_font_cn.h"\n\n',
        render_font_c("ui_font_cn_14", "Microsoft YaHei", 14, FW_SEMIBOLD, ascii_all + cn_all, "ui_font_ext_14", supersample=4),
        "\n",
        render_font_c("ui_font_cn_16", "Microsoft YaHei", 17, FW_BOLD, ascii_all + cn_all, "ui_font_ext_16", supersample=4),
        "\n",
        render_font_c("ui_font_num_60", "Segoe UI", 60, FW_SEMIBOLD, num_chars, "lv_font_montserrat_48", supersample=2),
    ]
    with open(out_c, "w", encoding="utf-8") as f:
        f.write("".join(parts))

    sz_kb = os.path.getsize(out_c) / 1024
    print(f"Generated {out_c} ({sz_kb:.1f} KB, {len(cn_all)} non-ASCII glyphs, auto-scanned {len(src_chars)} from UI sources)")


if __name__ == "__main__":
    main()

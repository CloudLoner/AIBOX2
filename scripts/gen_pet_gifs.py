import math
import os
from PIL import Image, ImageDraw

OUT_DIR = r"d:\Workspace\AIBOX\desk-companion\dist\pet-packs\01_pudding-cat-gif"
os.makedirs(OUT_DIR, exist_ok=True)

# 2x supersampled canvas -> downsampled to 220x176 for crisp anti-aliasing
W, H = 440, 352
OUT_W, OUT_H = 220, 176

# Palette (warm kawaii Mochi / Pudding Cat)
BG      = (255, 255, 255, 255)
OUTLINE = (90, 62, 54, 255)      # #5A3E36 warm cocoa
FUR     = (255, 253, 248, 255)   # #FFFDF8 creamy white
SHADE   = (248, 236, 222, 255)   # #F8ECDE soft warm belly shade
EAR_IN  = (255, 182, 200, 255)   # #FFB6C8 pastel pink
BLUSH   = (255, 155, 179, 210)   # rosy cheek
BLUSH_H = (255, 110, 130, 235)   # hot/flushed cheek
EYE     = (58, 38, 32, 255)      # #3A2620 deep espresso
WHITE   = (255, 255, 255, 255)
SHADOW  = (236, 240, 246, 255)   # soft floor shadow
TONGUE  = (255, 122, 148, 255)
BLUE    = (59, 130, 246, 255)
CYAN    = (6, 182, 212, 255)
PURPLE  = (168, 85, 247, 255)
GOLD    = (251, 191, 36, 255)
ORANGE  = (249, 115, 22, 255)
RED     = (239, 68, 68, 255)
GREEN   = (52, 211, 153, 255)
PINK    = (255, 107, 157, 255)
GRAY_L  = (226, 232, 240, 255)
GRAY_M  = (148, 163, 184, 255)
GRAY_D  = (51, 65, 85, 255)
CREAM_M = (253, 230, 138, 255)

LW = 7  # line width at 2x


def new_canvas():
    img = Image.new("RGBA", (W, H), BG)
    return img, ImageDraw.Draw(img, "RGBA")


def ellipse_c(d, cx, cy, rx, ry, fill=None, outline=None, width=LW):
    d.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=fill, outline=outline, width=width)


def draw_heart(d, cx, cy, r, color=PINK):
    # Cute plump heart
    d.ellipse([cx - r, cy - r * 0.7, cx + r * 0.05, cy + r * 0.35], fill=color)
    d.ellipse([cx - r * 0.05, cy - r * 0.7, cx + r, cy + r * 0.35], fill=color)
    d.polygon([
        (cx - r * 0.96, cy + r * 0.02),
        (cx + r * 0.96, cy + r * 0.02),
        (cx, cy + r * 1.15),
    ], fill=color)


def draw_star(d, cx, cy, r_out, r_in, color=GOLD, angle_deg=0, outline=None):
    pts = []
    for i in range(10):
        a = math.radians(angle_deg - 90 + i * 36)
        r = r_out if i % 2 == 0 else r_in
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    d.polygon(pts, fill=color, outline=outline)


def draw_sparkle(d, cx, cy, r, color=GOLD):
    pts = [
        (cx, cy - r), (cx + r * 0.28, cy - r * 0.28),
        (cx + r, cy), (cx + r * 0.28, cy + r * 0.28),
        (cx, cy + r), (cx - r * 0.28, cy + r * 0.28),
        (cx - r, cy), (cx - r * 0.28, cy - r * 0.28),
    ]
    d.polygon(pts, fill=color)


def draw_sweat(d, cx, cy, s=16, color=(56, 189, 248, 240)):
    d.polygon([(cx, cy - s * 1.2), (cx - s * 0.7, cy + s * 0.2), (cx + s * 0.7, cy + s * 0.2)], fill=color)
    ellipse_c(d, cx, cy + s * 0.25, s * 0.7, s * 0.7, fill=color, outline=None)
    ellipse_c(d, cx - s * 0.22, cy + s * 0.1, s * 0.18, s * 0.28, fill=WHITE, outline=None)


def draw_tail(d, bx, by, sway=0.0):
    # Thick fluffy curved tail on the right
    pts = []
    for i in range(9):
        t = i / 8.0
        x = bx + 78 + t * 52 + math.sin(t * math.pi + sway) * 14
        y = by + 48 - t * 62 + math.cos(sway) * 12 * t
        pts.append((x, y))
    # Outline then fill for smooth rounded tail
    for r, col in [(20, OUTLINE), (13, FUR)]:
        for i in range(len(pts) - 1):
            d.line([pts[i], pts[i + 1]], fill=col, width=r * 2)
        for p in pts:
            ellipse_c(d, p[0], p[1], r, r, fill=col, outline=None)


def draw_ear(d, cx, cy, side, tilt=0.0, droop=0.0):
    # side: -1 left, +1 right
    # Rounded cat ear polygon
    base_x = cx + side * 66
    base_y = cy - 64
    tip_x = cx + side * (98 + droop * 14) + tilt * 10
    tip_y = cy - (132 - droop * 22)
    inner_x = cx + side * 24
    inner_y = cy - 86
    outer_x = cx + side * 98
    outer_y = cy - 36

    pts = [(inner_x, inner_y), (tip_x, tip_y), (outer_x, outer_y)]
    d.polygon(pts, fill=FUR, outline=None)
    # Smooth rounded tip
    ellipse_c(d, tip_x, tip_y + 4, 12, 12, fill=FUR, outline=None)
    # Pink inner ear
    in_pts = [
        (inner_x + side * 12, inner_y + 10),
        (tip_x - side * 8, tip_y + 20),
        (outer_x - side * 16, outer_y - 4),
    ]
    d.polygon(in_pts, fill=EAR_IN)
    # Outer stroke along two exposed edges
    d.line([(inner_x, inner_y), (tip_x, tip_y)], fill=OUTLINE, width=LW, joint="curve")
    d.line([(tip_x, tip_y), (outer_x, outer_y)], fill=OUTLINE, width=LW, joint="curve")
    ellipse_c(d, tip_x, tip_y, LW / 2, LW / 2, fill=OUTLINE, outline=None)


def draw_cat_base(d, cx, cy, sx=1.0, sy=1.0, ear_l_droop=0.0, ear_r_droop=0.0,
                  tail_sway=0.0, show_shadow=True, shadow_scale=1.0, body_tint=None):
    # Floor shadow
    if show_shadow:
        ellipse_c(d, cx, 312, int(105 * shadow_scale), int(16 * shadow_scale), fill=SHADOW, outline=None)

    # Tail behind body
    draw_tail(d, cx, cy, sway=tail_sway)

    rx = int(112 * sx)
    ry = int(98 * sy)

    # Ears behind head contour
    draw_ear(d, cx, cy, -1, tilt=0, droop=ear_l_droop)
    draw_ear(d, cx, cy, +1, tilt=0, droop=ear_r_droop)

    # Squishy mochi cat body+head silhouette
    fur_col = body_tint if body_tint else FUR
    ellipse_c(d, cx, cy + 6, rx, ry, fill=fur_col, outline=OUTLINE, width=LW)
    # Soft warm belly shading at bottom
    d.pieslice([cx - rx + 10, cy + 6 - ry + 10, cx + rx - 10, cy + 6 + ry - 8],
               start=25, end=155, fill=SHADE)
    # Re-stroke bottom outline cleanly
    d.arc([cx - rx, cy + 6 - ry, cx + rx, cy + 6 + ry], start=15, end=165, fill=OUTLINE, width=LW)

    # Cute tiny forehead tabby stripes (3 soft caramel ticks)
    stripe_col = (224, 198, 174, 255)
    for dx, dy, h in [(-16, -ry + 18, 16), (0, -ry + 14, 20), (16, -ry + 18, 16)]:
        d.line([(cx + dx, cy + 6 + dy), (cx + dx, cy + 6 + dy + h)], fill=stripe_col, width=7)
        ellipse_c(d, cx + dx, cy + 6 + dy, 3, 3, fill=stripe_col)
        ellipse_c(d, cx + dx, cy + 6 + dy + h, 3, 3, fill=stripe_col)


def draw_blush(d, cx, cy, hot=False, extra=False):
    col = BLUSH_H if hot else BLUSH
    rx = 26 if (hot or extra) else 20
    ry = 14 if (hot or extra) else 11
    for side in (-1, 1):
        bx = cx + side * 64
        by = cy + 16
        ellipse_c(d, bx, by, rx, ry, fill=col, outline=None)
        if extra or hot:
            # cute diagonal blush hatch lines
            for k in (-8, 0, 8):
                d.line([(bx + k - 3, by + 5), (bx + k + 3, by - 5)], fill=(255, 90, 120, 220), width=3)


def draw_eyes(d, cx, cy, style="normal", look_x=0, look_y=0, phase=0.0):
    ey = cy - 6
    for side in (-1, 1):
        ex = cx + side * 42
        if style == "normal":
            ellipse_c(d, ex + look_x, ey + look_y, 17, 19, fill=EYE, outline=None)
            # Big sparkling catchlight + small secondary dot
            ellipse_c(d, ex + look_x - 5, ey + look_y - 6, 6, 7, fill=WHITE, outline=None)
            ellipse_c(d, ex + look_x + 5, ey + look_y + 6, 3, 3, fill=WHITE, outline=None)
        elif style == "half_blink":
            ellipse_c(d, ex + look_x, ey + look_y + 3, 17, 9, fill=EYE, outline=None)
            ellipse_c(d, ex + look_x - 4, ey + look_y + 1, 4, 3, fill=WHITE, outline=None)
            d.line([(ex - 18, ey - 3), (ex + 18, ey - 3)], fill=OUTLINE, width=6)
        elif style == "closed":
            d.arc([ex - 18, ey - 6, ex + 18, ey + 16], start=10, end=170, fill=OUTLINE, width=7)
        elif style == "happy":  # ^ ^
            d.arc([ex - 19, ey - 10, ex + 19, ey + 18], start=195, end=345, fill=OUTLINE, width=8)
        elif style == "squeeze":  # > <
            if side == -1:
                d.line([(ex - 14, ey - 12), (ex + 12, ey), (ex - 14, ey + 12)], fill=OUTLINE, width=8, joint="curve")
            else:
                d.line([(ex + 14, ey - 12), (ex - 12, ey), (ex + 14, ey + 12)], fill=OUTLINE, width=8, joint="curve")
        elif style == "sleep":  # u u
            d.arc([ex - 18, ey - 4, ex + 18, ey + 16], start=15, end=165, fill=OUTLINE, width=7)
        elif style == "star":
            ellipse_c(d, ex, ey, 19, 20, fill=EYE, outline=None)
            draw_star(d, ex, ey, 15, 6, color=GOLD, angle_deg=phase * 25)
            ellipse_c(d, ex - 6, ey - 7, 4, 4, fill=WHITE, outline=None)
        elif style == "wide":
            ellipse_c(d, ex + look_x, ey + look_y, 20, 22, fill=EYE, outline=None)
            ellipse_c(d, ex + look_x - 6, ey + look_y - 7, 7, 8, fill=WHITE, outline=None)
            ellipse_c(d, ex + look_x + 6, ey + look_y + 6, 4, 4, fill=WHITE, outline=None)
        elif style == "dizzy":
            # Spinning spiral @ @
            pts = []
            for k in range(28):
                t = k / 27.0
                ang = t * 4.5 * math.pi + phase * 2 * math.pi * side
                r = 2 + t * 17
                pts.append((ex + r * math.cos(ang), ey + r * math.sin(ang)))
            d.line(pts, fill=OUTLINE, width=6, joint="curve")


def draw_mouth(d, cx, cy, style="w"):
    my = cy + 16
    # tiny pink nose
    d.polygon([(cx - 5, my - 10), (cx + 5, my - 10), (cx, my - 4)], fill=EAR_IN)
    if style == "w":
        d.arc([cx - 18, my - 8, cx + 1, my + 12], start=10, end=170, fill=OUTLINE, width=6)
        d.arc([cx - 1, my - 8, cx + 18, my + 12], start=10, end=170, fill=OUTLINE, width=6)
    elif style == "happy_open":
        d.arc([cx - 18, my - 8, cx + 1, my + 8], start=10, end=170, fill=OUTLINE, width=6)
        d.arc([cx - 1, my - 8, cx + 18, my + 8], start=10, end=170, fill=OUTLINE, width=6)
        d.pieslice([cx - 13, my - 2, cx + 13, my + 24], start=0, end=180, fill=TONGUE, outline=OUTLINE, width=5)
    elif style == "D":
        d.pieslice([cx - 18, my - 6, cx + 18, my + 26], start=0, end=180, fill=TONGUE, outline=OUTLINE, width=6)
        d.line([(cx - 18, my + 10), (cx + 18, my + 10)], fill=OUTLINE, width=5)
    elif style == "o":
        ellipse_c(d, cx, my + 8, 9, 11, fill=TONGUE, outline=OUTLINE, width=5)
    elif style == "pant":
        d.arc([cx - 16, my - 6, cx + 16, my + 12], start=190, end=350, fill=OUTLINE, width=6)
        d.rounded_rectangle([cx - 10, my + 2, cx + 10, my + 28], radius=10, fill=TONGUE, outline=OUTLINE, width=5)
        d.line([(cx, my + 8), (cx, my + 20)], fill=(220, 70, 95, 255), width=3)
    elif style == "wavy":
        pts = [(cx - 18 + i * 6, my + 6 + (5 if i % 2 == 0 else -5)) for i in range(7)]
        d.line(pts, fill=OUTLINE, width=6, joint="curve")
    elif style == "smug":
        d.arc([cx - 16, my - 6, cx + 18, my + 16], start=15, end=145, fill=OUTLINE, width=6)
    elif style == "sip":
        d.arc([cx - 10, my - 2, cx + 10, my + 12], start=195, end=345, fill=OUTLINE, width=6)


def draw_paw(d, x, y, rx=22, ry=19, show_pads=False):
    ellipse_c(d, x, y, rx, ry, fill=FUR, outline=OUTLINE, width=LW)
    if show_pads:
        ellipse_c(d, x, y + 3, 8, 6, fill=EAR_IN)
        for dx, dy in [(-8, -5), (0, -8), (8, -5)]:
            ellipse_c(d, x + dx, y + dy, 3.5, 3.5, fill=EAR_IN)


def draw_glasses(d, cx, cy):
    ey = cy - 6
    for side in (-1, 1):
        ex = cx + side * 42
        ellipse_c(d, ex, ey, 28, 26, fill=None, outline=BLUE, width=6)
        d.line([(ex - 16, ey - 12), (ex - 8, ey - 18)], fill=WHITE, width=4)
    d.line([(cx - 14, ey - 2), (cx + 14, ey - 2)], fill=BLUE, width=6)


def draw_sunglasses(d, cx, cy, shine_x=0):
    ey = cy - 6
    for side in (-1, 1):
        ex = cx + side * 42
        d.rounded_rectangle([ex - 32, ey - 18, ex + 32, ey + 20], radius=12, fill=GRAY_D, outline=OUTLINE, width=5)
        # Moving diagonal shine
        sx = ex - 18 + shine_x
        d.line([(sx, ey - 14), (sx + 10, ey + 14)], fill=(255, 255, 255, 180), width=7)
    d.line([(cx - 10, ey - 4), (cx + 10, ey - 4)], fill=GRAY_D, width=7)


def draw_keyboard(d, y=288, press_l=False, press_r=False):
    # Cute compact desk + mechanical keyboard
    d.rounded_rectangle([68, y - 16, 372, y + 36], radius=16, fill=GRAY_L, outline=OUTLINE, width=6)
    # Key rows
    for row in range(2):
        ky = y - 6 + row * 17
        for col in range(8):
            kx = 86 + col * 34
            is_pressed = (press_l and col in (1, 2) and row == 0) or (press_r and col in (5, 6) and row == 0)
            kcol = (147, 197, 253, 255) if is_pressed else WHITE
            d.rounded_rectangle([kx, ky + (3 if is_pressed else 0), kx + 26, ky + 12 + (3 if is_pressed else 0)],
                                radius=4, fill=kcol, outline=GRAY_M, width=2)


def save_gif(name, frames, durations):
    # Downsample 2x -> 1x with LANCZOS and quantize cleanly
    out_frames = []
    for f in frames:
        small = f.convert("RGB").resize((OUT_W, OUT_H), Image.Resampling.LANCZOS)
        out_frames.append(small.quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE))
    path = os.path.join(OUT_DIR, name)
    out_frames[0].save(
        path,
        save_all=True,
        append_images=out_frames[1:],
        duration=durations,
        loop=0,
        optimize=False,
    )
    print(f"Saved {name}: {len(out_frames)} frames, {os.path.getsize(path)} bytes")


# =====================================================================
# 1. coding_1.gif: Bongo-Cat rapid keyboard typing + glasses + sparks!
# =====================================================================
def gen_coding_1():
    frames = []
    for i in range(8):
        img, d = new_canvas()
        left_down = (i % 2 == 0)
        squash = 0.03 if left_down else -0.02
        cy = 186 + (4 if i % 2 == 0 else -2)
        look_x = -4 if (i % 4 < 2) else 4
        draw_cat_base(d, 220, cy, sx=1.0 + squash, sy=1.0 - squash,
                      ear_l_droop=0.15 if left_down else 0.0,
                      ear_r_droop=0.0 if left_down else 0.15,
                      tail_sway=i * 0.8)
        draw_blush(d, 220, cy)
        draw_eyes(d, 220, cy, style="wide" if i == 6 else "normal", look_x=look_x, look_y=3)
        draw_glasses(d, 220, cy)
        draw_mouth(d, 220, cy, style="D" if i in (2, 6) else "w")
        draw_keyboard(d, y=288, press_l=left_down, press_r=not left_down)
        # Alternating rapid paws slapping keyboard!
        if left_down:
            draw_paw(d, 152, 274, 24, 18, show_pads=False)
            draw_paw(d, 290, 232, 22, 20, show_pads=True)
            draw_sparkle(d, 126, 250, 14, color=CYAN)
            draw_sparkle(d, 178, 254, 10, color=GOLD)
        else:
            draw_paw(d, 150, 232, 22, 20, show_pads=True)
            draw_paw(d, 288, 274, 24, 18, show_pads=False)
            draw_sparkle(d, 314, 250, 14, color=BLUE)
            draw_sparkle(d, 264, 254, 10, color=GOLD)
        frames.append(img)
    save_gif("coding_1.gif", frames, [90] * 8)


# =====================================================================
# 2. coding_2.gif: Deep thinking -> AHA! Glowing lightbulb + starry eyes
# =====================================================================
def gen_coding_2():
    frames = []
    for i in range(10):
        img, d = new_canvas()
        aha = (i >= 5)
        cy = 198 - (10 if i == 6 else (4 if aha else 0))
        draw_cat_base(d, 220, cy,
                      sx=0.97 if i == 6 else 1.0,
                      sy=1.04 if i == 6 else 1.0,
                      ear_l_droop=0.1 if not aha else -0.1,
                      tail_sway=i * 0.5)
        draw_blush(d, 220, cy, extra=aha)
        if not aha:
            eye_st = "half_blink" if i == 2 else "normal"
            draw_eyes(d, 220, cy, style=eye_st, look_x=7, look_y=-5)
            draw_mouth(d, 220, cy, style="o" if i in (3, 4) else "w")
            # One paw resting on chin thinking
            draw_paw(d, 166, 254, 22, 18)
            draw_paw(d, 252, 228, 21, 19, show_pads=True)
            # Floating thought dots ...
            for k in range(min(3, i + 1)):
                ellipse_c(d, 332 + k * 22, 118 - k * 16, 7 + k * 2, 7 + k * 2, fill=BLUE)
        else:
            draw_eyes(d, 220, cy, style="star", phase=i)
            draw_mouth(d, 220, cy, style="happy_open")
            draw_paw(d, 146, 232, 22, 20, show_pads=True)
            draw_paw(d, 294, 232, 22, 20, show_pads=True)
            # Glowing yellow lightbulb above head!
            bx, by = 344, 84
            glow_r = 38 + (i % 2) * 8
            ellipse_c(d, bx, by, glow_r, glow_r, fill=(254, 240, 138, 130))
            ellipse_c(d, bx, by, 24, 24, fill=GOLD, outline=OUTLINE, width=5)
            d.rounded_rectangle([bx - 10, by + 20, bx + 10, by + 34], radius=4, fill=GRAY_M, outline=OUTLINE, width=4)
            for ang in range(0, 360, 45):
                a = math.radians(ang + i * 10)
                d.line([(bx + 30 * math.cos(a), by + 30 * math.sin(a)),
                        (bx + 42 * math.cos(a), by + 42 * math.sin(a))], fill=GOLD, width=5)
        frames.append(img)
    save_gif("coding_2.gif", frames, [140, 140, 120, 140, 140, 110, 120, 120, 120, 140])


# =====================================================================
# 3. coding_3.gif: Sipping hot coffee with rising steam & happy blush
# =====================================================================
def gen_coding_3():
    frames = []
    for i in range(10):
        img, d = new_canvas()
        sipping = i in (3, 4, 5, 6)
        cy = 196
        draw_cat_base(d, 220, cy, tail_sway=i * 0.4)
        draw_blush(d, 220, cy, extra=i >= 5)
        if sipping:
            draw_eyes(d, 220, cy, style="happy")
            draw_mouth(d, 220, cy, style="sip")
        else:
            draw_eyes(d, 220, cy, style="half_blink" if i == 8 else "normal")
            draw_mouth(d, 220, cy, style="happy_open" if i >= 7 else "w")

        # Coffee mug lifted during sip!
        mug_y = 228 if sipping else 258
        if i in (2, 7):
            mug_y = 242
        mx = 220
        # Mug handle
        ellipse_c(d, mx + 34, mug_y + 18, 16, 16, fill=None, outline=OUTLINE, width=6)
        # Mug body
        d.rounded_rectangle([mx - 34, mug_y - 12, mx + 34, mug_y + 46], radius=14,
                            fill=CREAM_M, outline=OUTLINE, width=6)
        # Coffee band
        d.rectangle([mx - 31, mug_y + 8, mx + 31, mug_y + 24], fill=ORANGE)
        # Both paws holding the warm mug
        draw_paw(d, mx - 40, mug_y + 18, 20, 18)
        draw_paw(d, mx + 40, mug_y + 18, 20, 18)
        # Rising animated steam curls
        for k in range(3):
            sx = mx - 18 + k * 18 + math.sin(i * 0.9 + k) * 6
            sy = mug_y - 22 - ((i * 8 + k * 14) % 36)
            d.arc([sx - 8, sy - 12, sx + 8, sy + 12], start=90, end=270, fill=(203, 213, 225, 220), width=5)
        if i >= 6:
            draw_heart(d, 316, 134 - (i - 6) * 14, 15, PINK)
        frames.append(img)
    save_gif("coding_3.gif", frames, [130] * 10)


# =====================================================================
# 4. idle_1.gif: Cute sitting + natural blinking + tail wag + waving paw!
# =====================================================================
def gen_idle_1():
    frames = []
    for i in range(10):
        img, d = new_canvas()
        cy = 198 + int(math.sin(i * math.pi / 5) * 4)
        draw_cat_base(d, 220, cy,
                      ear_r_droop=0.12 if i in (3, 4) else 0.0,
                      tail_sway=i * 0.7)
        draw_blush(d, 220, cy)
        # Natural blink on frames 4-5
        if i == 4:
            eye_st = "half_blink"
        elif i == 5:
            eye_st = "closed"
        elif i in (7, 8):
            eye_st = "happy"
        else:
            eye_st = "normal"
        draw_eyes(d, 220, cy, style=eye_st)
        draw_mouth(d, 220, cy, style="happy_open" if i in (6, 7, 8) else "w")
        # Left paw resting, right paw waving side-to-side!
        draw_paw(d, 166, 272, 23, 18)
        wave_x = 304 + int(math.sin(i * 1.3) * 18)
        wave_y = 216 + int(math.cos(i * 1.3) * 10)
        draw_paw(d, wave_x, wave_y, 22, 20, show_pads=True)
        if i in (6, 7, 8):
            draw_sparkle(d, wave_x + 28, wave_y - 24, 13, GOLD)
        frames.append(img)
    save_gif("idle_1.gif", frames, [120] * 10)


# =====================================================================
# 5. idle_2.gif: Cozy sleeping + breathing + inflating snot bubble + Zzz!
# =====================================================================
def gen_idle_2():
    frames = []
    for i in range(10):
        img, d = new_canvas()
        breath = math.sin(i * 2 * math.pi / 10)
        cy = 208 - int(breath * 4)
        draw_cat_base(d, 220, cy, sx=1.06 - breath * 0.03, sy=0.94 + breath * 0.04,
                      ear_l_droop=0.35, ear_r_droop=0.35, tail_sway=breath * 0.3)
        draw_blush(d, 220, cy)
        draw_eyes(d, 220, cy, style="sleep")
        draw_mouth(d, 220, cy, style="sip")
        draw_paw(d, 162, 278, 24, 16)
        draw_paw(d, 278, 278, 24, 16)
        # Expanding/shrinking translucent sleep bubble!
        br = int(14 + (breath + 1.0) * 12)
        ellipse_c(d, 242, cy + 20, br, br, fill=(186, 230, 253, 145), outline=(56, 189, 248, 220), width=4)
        ellipse_c(d, 242 - br // 3, cy + 20 - br // 3, max(3, br // 4), max(3, br // 4), fill=WHITE)
        # Rising Z z z
        for k in range(3):
            t = ((i + k * 3.3) % 10) / 10.0
            zx = 310 + k * 24 + int(math.sin(t * 4) * 8)
            zy = int(165 - t * 115)
            sz = int(12 + k * 4)
            col = (99, 102, 241, int(240 * (1.0 - t * 0.6)))
            d.line([(zx - sz, zy - sz), (zx + sz, zy - sz), (zx - sz, zy + sz), (zx + sz, zy + sz)],
                   fill=col, width=5, joint="curve")
        frames.append(img)
    save_gif("idle_2.gif", frames, [140] * 10)


# =====================================================================
# 6. idle_3.gif: Curious eye-tracking + playful paws batting at butterfly!
# =====================================================================
def gen_idle_3():
    frames = []
    for i in range(10):
        img, d = new_canvas()
        t = i / 10.0
        # Butterfly arc across top
        bfx = int(95 + 250 * (0.5 - 0.5 * math.cos(t * 2 * math.pi)))
        bfy = int(78 - 26 * math.sin(t * 2 * math.pi) + (6 if i % 2 == 0 else -6))
        look_x = int((bfx - 220) / 18)
        cy = 204
        draw_cat_base(d, 220, cy, tail_sway=i * 0.85)
        draw_blush(d, 220, cy)
        draw_eyes(d, 220, cy, style="wide", look_x=look_x, look_y=-7)
        draw_mouth(d, 220, cy, style="o" if i in (4, 5) else "w")
        # Paws reaching up toward butterfly!
        reach = 1 if i in (3, 4, 5, 6) else 0
        draw_paw(d, 158 + look_x * 2, 244 - reach * 26, 22, 20, show_pads=True)
        draw_paw(d, 282 + look_x * 2, 250 - reach * 18, 22, 20, show_pads=True)
        # Cute pastel fluttering butterfly
        wing_w = 18 if i % 2 == 0 else 8
        ellipse_c(d, bfx - wing_w, bfy - 6, wing_w, 14, fill=GOLD, outline=OUTLINE, width=4)
        ellipse_c(d, bfx + wing_w, bfy - 6, wing_w, 14, fill=GOLD, outline=OUTLINE, width=4)
        ellipse_c(d, bfx - wing_w * 0.7, bfy + 8, wing_w * 0.7, 9, fill=PINK, outline=OUTLINE, width=3)
        ellipse_c(d, bfx + wing_w * 0.7, bfy + 8, wing_w * 0.7, 9, fill=PINK, outline=OUTLINE, width=3)
        ellipse_c(d, bfx, bfy, 5, 14, fill=OUTLINE)
        frames.append(img)
    save_gif("idle_3.gif", frames, [110] * 10)


# =====================================================================
# 7. hot_1.gif: Overheated! Flushed face, panting, rapid fanning + sweat!
# =====================================================================
def gen_hot_1():
    frames = []
    for i in range(8):
        img, d = new_canvas()
        cx = 220 + (-4 if i % 2 == 0 else 4)
        cy = 198
        draw_cat_base(d, cx, cy, ear_l_droop=0.4, ear_r_droop=0.4,
                      tail_sway=i * 1.1, body_tint=(255, 241, 242, 255))
        draw_blush(d, cx, cy, hot=True)
        draw_eyes(d, cx, cy, style="squeeze")
        draw_mouth(d, cx, cy, style="pant")
        # Left paw wiping forehead, right paw rapidly waving folding fan!
        draw_paw(d, cx - 72, 252, 22, 18)
        fan_ang = -35 + (i % 2) * 55
        fx, fy = cx + 82, 232
        d.pieslice([fx - 52, fy - 52, fx + 52, fy + 52],
                   start=190 + fan_ang, end=295 + fan_ang, fill=CYAN, outline=OUTLINE, width=5)
        draw_paw(d, fx, fy + 6, 21, 18)
        # Flying sweat drops & red steam puffs!
        draw_sweat(d, cx - 98, 128 + (i % 4) * 18, s=15)
        draw_sweat(d, cx + 106, 106 + ((i + 2) % 4) * 16, s=13)
        for k in range(3):
            sy = 78 - ((i * 10 + k * 20) % 55)
            sr = 12 + (k % 2) * 5
            ellipse_c(d, cx - 34 + k * 34, sy, sr, sr, fill=(252, 165, 165, 190))
        frames.append(img)
    save_gif("hot_1.gif", frames, [90] * 8)


# =====================================================================
# 8. ai_1.gif: Cheering for AI with two glowing lightsticks + starry eyes!
# =====================================================================
def gen_ai_1():
    frames = []
    for i in range(8):
        img, d = new_canvas()
        bounce = -10 if i % 2 == 0 else 4
        cy = 200 + bounce
        swing = math.sin(i * math.pi / 2)
        draw_cat_base(d, 220, cy, sx=1.0 - bounce * 0.004, sy=1.0 + bounce * 0.004, tail_sway=i * 0.9)
        draw_blush(d, 220, cy, extra=True)
        draw_eyes(d, 220, cy, style="star", phase=i)
        draw_mouth(d, 220, cy, style="D")
        # Left purple lightstick & Right cyan lightstick waving!
        for side, col in [(-1, PURPLE), (1, CYAN)]:
            px = 220 + side * 96
            py = cy + 16 + int(swing * 18 * side)
            tx = px + side * int(34 + swing * 22)
            ty = py - 74
            # Glow halo
            d.line([(px, py), (tx, ty)], fill=(col[0], col[1], col[2], 95), width=26)
            d.line([(px, py), (tx, ty)], fill=col, width=13)
            ellipse_c(d, tx, ty, 7, 7, fill=WHITE)
            draw_paw(d, px, py, 21, 19)
        # Floating stars & sparks
        draw_star(d, 96, 86 + (i % 2) * 14, 15, 7, GOLD, angle_deg=i * 20)
        draw_star(d, 346, 94 - (i % 2) * 14, 14, 6, PINK, angle_deg=-i * 20)
        draw_sparkle(d, 220, 62 + (i % 2) * 8, 15, CYAN)
        frames.append(img)
    save_gif("ai_1.gif", frames, [90] * 8)


# =====================================================================
# 9. offwork_1.gif: Cool sunglasses with sweeping shine + grooving + confetti!
# =====================================================================
def gen_offwork_1():
    frames = []
    confetti_cols = [PINK, GOLD, GREEN, BLUE, PURPLE]
    for i in range(8):
        img, d = new_canvas()
        groove_x = int(math.sin(i * math.pi / 2) * 10)
        groove_y = -6 if i % 2 == 0 else 4
        cx, cy = 220 + groove_x, 198 + groove_y
        draw_cat_base(d, cx, cy, tail_sway=i * 0.9)
        draw_blush(d, cx, cy)
        draw_sunglasses(d, cx, cy, shine_x=(i * 5) % 32)
        draw_mouth(d, cx, cy, style="smug")
        draw_paw(d, cx - 86, cy + 40 - (14 if i % 2 == 0 else 0), 22, 19, show_pads=True)
        draw_paw(d, cx + 86, cy + 40 - (0 if i % 2 == 0 else 14), 22, 19, show_pads=True)
        # Falling colorful confetti
        for k in range(8):
            cfx = 52 + k * 48 + int(math.sin(i + k) * 10)
            cfy = (k * 37 + i * 28) % 240 + 24
            col = confetti_cols[k % len(confetti_cols)]
            d.rounded_rectangle([cfx - 6, cfy - 4, cfx + 6, cfy + 4], radius=2, fill=col)
        frames.append(img)
    save_gif("offwork_1.gif", frames, [100] * 8)


# =====================================================================
# 10. offwork_2.gif: Joyful jump with squash-and-stretch + fireworks!
# =====================================================================
def gen_offwork_2():
    frames = []
    # Jump trajectory: crouch -> launch -> peak -> peak -> descend -> land squish
    ys = [212, 192, 160, 148, 160, 192, 214, 204]
    sxs = [1.10, 0.94, 0.92, 0.95, 0.94, 0.96, 1.12, 1.02]
    sys = [0.90, 1.08, 1.10, 1.06, 1.08, 1.04, 0.88, 0.98]
    for i in range(8):
        img, d = new_canvas()
        cy = ys[i]
        in_air = cy < 195
        sh_scale = 0.72 if in_air else 1.08
        draw_cat_base(d, 220, cy, sx=sxs[i], sy=sys[i],
                      tail_sway=i * 1.0, shadow_scale=sh_scale)
        draw_blush(d, 220, cy, extra=True)
        draw_eyes(d, 220, cy, style="happy")
        draw_mouth(d, 220, cy, style="D" if in_air else "happy_open")
        paw_y = cy - 12 if in_air else cy + 54
        draw_paw(d, 128, paw_y, 22, 20, show_pads=True)
        draw_paw(d, 312, paw_y, 22, 20, show_pads=True)
        if in_air:
            draw_star(d, 84, 96, 17, 7, GOLD, angle_deg=i * 25)
            draw_star(d, 356, 92, 17, 7, PINK, angle_deg=-i * 25)
            draw_sparkle(d, 130, 56, 14, CYAN)
            draw_sparkle(d, 312, 60, 14, GREEN)
        frames.append(img)
    save_gif("offwork_2.gif", frames, [100] * 8)


# =====================================================================
# 11. happy_1.gif: Head-pat bliss! Nuzzling + purring + rising hearts!
# =====================================================================
def gen_happy_1():
    frames = []
    for i in range(8):
        img, d = new_canvas()
        nuzzle_x = int(math.sin(i * math.pi / 2) * 9)
        cy = 202 + (3 if i % 2 == 0 else -3)
        cx = 220 + nuzzle_x
        draw_cat_base(d, cx, cy, sx=1.04, sy=0.96,
                      ear_l_droop=0.22, ear_r_droop=0.22, tail_sway=i * 1.3)
        draw_blush(d, cx, cy, extra=True)
        draw_eyes(d, cx, cy, style="happy" if i % 2 == 0 else "squeeze")
        draw_mouth(d, cx, cy, style="happy_open")
        # Both paws hugging cheeks cutely!
        draw_paw(d, cx - 72, cy + 44, 22, 19, show_pads=True)
        draw_paw(d, cx + 72, cy + 44, 22, 19, show_pads=True)
        # Rising floating hearts!
        for k, (hx_base, col, sz) in enumerate([(100, PINK, 18), (340, RED, 16), (220, PINK, 15)]):
            hy = int(170 - ((i * 20 + k * 45) % 135))
            hx = hx_base + int(math.sin(i + k * 2) * 12)
            draw_heart(d, hx, hy, sz, col)
        frames.append(img)
    save_gif("happy_1.gif", frames, [100] * 8)


# =====================================================================
# 12. dizzy_1.gif: Shaken! Spinning spiral eyes + orbiting golden stars!
# =====================================================================
def gen_dizzy_1():
    frames = []
    for i in range(8):
        img, d = new_canvas()
        cx = 220 + int(math.sin(i * math.pi / 2) * 14)
        cy = 202
        draw_cat_base(d, cx, cy, ear_l_droop=0.45, ear_r_droop=0.45, tail_sway=i * 1.2)
        draw_blush(d, cx, cy)
        draw_eyes(d, cx, cy, style="dizzy", phase=i / 8.0)
        draw_mouth(d, cx, cy, style="wavy")
        draw_paw(d, cx - 92, cy + 28 + (10 if i % 2 == 0 else -10), 21, 19, show_pads=True)
        draw_paw(d, cx + 92, cy + 28 + (-10 if i % 2 == 0 else 10), 21, 19, show_pads=True)
        # 3 orbiting golden stars around top of head!
        d.arc([cx - 88, cy - 152, cx + 88, cy - 104], start=0, end=360, fill=(203, 213, 225, 180), width=4)
        for k in range(3):
            ang = (i / 8.0 + k / 3.0) * 2 * math.pi
            sx = cx + int(86 * math.cos(ang))
            sy = cy - 128 + int(22 * math.sin(ang))
            draw_star(d, sx, sy, 16, 7, GOLD, angle_deg=i * 30 + k * 40, outline=OUTLINE)
        frames.append(img)
    save_gif("dizzy_1.gif", frames, [90] * 8)


if __name__ == "__main__":
    gen_coding_1()
    gen_coding_2()
    gen_coding_3()
    gen_idle_1()
    gen_idle_2()
    gen_idle_3()
    gen_hot_1()
    gen_ai_1()
    gen_offwork_1()
    gen_offwork_2()
    gen_happy_1()
    gen_dizzy_1()
    print("All 12 multi-frame expressive Pudding Cat GIFs generated!")

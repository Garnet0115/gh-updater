#!/usr/bin/env python3
"""Generate gh-updater icon candidates (512px PNG) and the final NRO icon.

Usage:
  python3 tools/make_icon.py candidates [outdir]   # icon-a/b/c.png previews
  python3 tools/make_icon.py final <a|b|c> [out]   # 256x256 icon.jpg for elf2nro
"""
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

SS = 4  # supersample factor
BG = (13, 17, 23)        # GitHub-dark
CARD = (22, 27, 34)
GREEN = (63, 185, 80)
TEAL = (46, 230, 168)
WHITE = (240, 246, 252)
MUTED = (139, 148, 158)
FONT_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def canvas(size):
    img = Image.new("RGB", (size * SS, size * SS), BG)
    return img, ImageDraw.Draw(img)


def finish(img, size):
    return img.resize((size, size), Image.LANCZOS)


def arrow_head(d, cx, cy, angle, length, width, color):
    """Triangle arrowhead pointing along angle (radians, screen coords)."""
    tip = (cx + length * math.cos(angle), cy + length * math.sin(angle))
    base_c = (cx - length * 0.35 * math.cos(angle), cy - length * 0.35 * math.sin(angle))
    perp = angle + math.pi / 2
    p1 = (base_c[0] + width / 2 * math.cos(perp), base_c[1] + width / 2 * math.sin(perp))
    p2 = (base_c[0] - width / 2 * math.cos(perp), base_c[1] - width / 2 * math.sin(perp))
    d.polygon([tip, p1, p2], fill=color)


def icon_a(size=512):
    """Circular update arrows around a bold down-arrow (download/update)."""
    img, d = canvas(size)
    s = size * SS
    cx = cy = s / 2
    r = s * 0.34
    w = s * 0.075
    # two arcs with gaps, arrowheads at ends (clockwise motion)
    for start, end in [(35, 175), (215, 355)]:
        d.arc([cx - r, cy - r, cx + r, cy + r], start, end, fill=GREEN, width=int(w))
        a = math.radians(end)
        ex, ey = cx + r * math.cos(a), cy + r * math.sin(a)
        arrow_head(d, ex, ey, a + math.pi / 2, s * 0.11, s * 0.13, GREEN)
    # center down-arrow
    aw = s * 0.085
    d.rounded_rectangle([cx - aw / 2, cy - s * 0.17, cx + aw / 2, cy + s * 0.09],
                        radius=aw / 2, fill=WHITE)
    arrow_head(d, cx, cy + s * 0.13, math.pi / 2, s * 0.15, s * 0.24, WHITE)
    return finish(img, size)


def icon_b(size=512):
    """Rounded card, bold 'gh' letters, green update-arrow badge."""
    img, d = canvas(size)
    s = size * SS
    m = s * 0.09
    d.rounded_rectangle([m, m, s - m, s - m], radius=s * 0.16, fill=CARD,
                        outline=(48, 54, 61), width=int(s * 0.012))
    font = ImageFont.truetype(FONT_BOLD, int(s * 0.42))
    d.text((s * 0.47, s * 0.52), "gh", font=font, fill=WHITE, anchor="mm")
    # badge: green circle + white up arrow, bottom-right
    bx, by, br = s * 0.74, s * 0.74, s * 0.155
    d.ellipse([bx - br, by - br, bx + br, by + br], fill=GREEN)
    aw = s * 0.045
    d.rounded_rectangle([bx - aw / 2, by - s * 0.015, bx + aw / 2, by + s * 0.085],
                        radius=aw / 2, fill=BG)
    arrow_head(d, bx, by - s * 0.055, -math.pi / 2, s * 0.09, s * 0.15, BG)
    return finish(img, size)


def icon_c(size=512):
    """Package box with an upward arrow rising out of it (new release)."""
    img, d = canvas(size)
    s = size * SS
    cx = s / 2
    # up arrow
    aw = s * 0.09
    d.rounded_rectangle([cx - aw / 2, s * 0.30, cx + aw / 2, s * 0.52],
                        radius=aw / 2, fill=TEAL)
    arrow_head(d, cx, s * 0.20, -math.pi / 2, s * 0.16, s * 0.26, TEAL)
    # open box: trapezoid body + flaps
    top_y, bot_y = s * 0.56, s * 0.84
    d.polygon([(s * 0.24, top_y), (s * 0.76, top_y), (s * 0.70, bot_y), (s * 0.30, bot_y)],
              fill=(33,38,45), outline=MUTED)
    d.line([(s * 0.24, top_y), (s * 0.76, top_y)], fill=WHITE, width=int(s * 0.02))
    d.polygon([(s * 0.24, top_y), (s * 0.13, s * 0.46), (s * 0.30, s * 0.46), (s * 0.38, top_y)],
              fill=(33, 38, 45), outline=MUTED)
    d.polygon([(s * 0.76, top_y), (s * 0.87, s * 0.46), (s * 0.70, s * 0.46), (s * 0.62, top_y)],
              fill=(33, 38, 45), outline=MUTED)
    # tape stripe
    d.rectangle([cx - s * 0.035, top_y, cx + s * 0.035, bot_y - s * 0.02], fill=GREEN)
    return finish(img, size)


ICONS = {"a": icon_a, "b": icon_b, "c": icon_c}

if __name__ == "__main__":
    mode = sys.argv[1] if len(sys.argv) > 1 else "candidates"
    if mode == "candidates":
        outdir = sys.argv[2] if len(sys.argv) > 2 else "."
        os.makedirs(outdir, exist_ok=True)
        for key, fn in ICONS.items():
            path = os.path.join(outdir, f"icon-{key}.png")
            fn(512).save(path)
            print(path)
    elif mode == "final":
        key = sys.argv[2]
        out = sys.argv[3] if len(sys.argv) > 3 else "icon.jpg"
        ICONS[key](256).save(out, "JPEG", quality=95)
        print(out)
    else:
        sys.exit(__doc__)

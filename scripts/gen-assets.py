#!/usr/bin/env python3
"""Draws the XMB pictures: ICON0.PNG (320x176) and PIC1.PNG (1920x1080).

The logo is a jellyfish whose bell carries a play symbol. Needs Pillow; the
results are committed, so building JellyPS3 does not require it."""
import math
import pathlib
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = pathlib.Path(__file__).resolve().parent.parent
VIOLET, BLUE = (154, 92, 245), (61, 139, 255)
SS = 3  # supersampling


def mix(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def gradient(size, top, bottom):
    strip = Image.new("RGB", (1, 256))
    for y in range(256):
        strip.putpixel((0, y), mix(top, bottom, y / 255))
    return strip.resize(size, Image.BICUBIC)


def logo(size):
    """RGBA logo in a size x size square."""
    s = size * SS
    mask = Image.new("L", (s, s), 0)
    d = ImageDraw.Draw(mask)
    x0, x1, top, rim = .14 * s, .86 * s, .06 * s, .52 * s
    d.pieslice((x0, top, x1, 2 * rim - top), 180, 360, fill=255)
    # Scalloped rim.
    n = 4
    w = (x1 - x0) / n
    for i in range(n):
        d.ellipse((x0 + i * w, rim - w * .32, x0 + (i + 1) * w, rim + w * .32), fill=255)
    # Tentacles: tapering waves of different lengths.
    for i, (length, phase) in enumerate([(.24, 0), (.36, 1.3), (.36, 2.6), (.24, 3.9)]):
        cx = x0 + (i + .5) * w
        steps = 160
        for k in range(steps + 1):
            t = k / steps
            r = (.030 - .018 * t) * s
            x = cx + math.sin(phase + t * 5.2) * .028 * s * min(1, t * 3)
            y = rim + t * length * s
            d.ellipse((x - r, y - r, x + r, y + r), fill=255)
    # Play symbol cut out of the bell, with rounded corners.
    cx, cy, r = .515 * s, .335 * s, .115 * s
    tri = [(cx + r * math.cos(a), cy + r * math.sin(a)) for a in (0, 2 * math.pi / 3, 4 * math.pi / 3)]
    d.polygon(tri, fill=0)
    for i in range(3):
        d.line([tri[i], tri[(i + 1) % 3]], fill=0, width=round(.035 * s))
    for x, y in tri:
        q = .0175 * s
        d.ellipse((x - q, y - q, x + q, y + q), fill=0)
    img = gradient((s, s), VIOLET, BLUE).convert("RGBA")
    img.putalpha(mask)
    return img.resize((size, size), Image.LANCZOS)


def glow(size, spots):
    out = Image.new("RGB", size)
    for cx, cy, r, color in spots:
        m = Image.new("L", (size[0] // 8, size[1] // 8), 0)
        ImageDraw.Draw(m).ellipse([(v / 8) for v in (cx - r, cy - r, cx + r, cy + r)], fill=150)
        m = m.filter(ImageFilter.GaussianBlur(r / 18)).resize(size, Image.BICUBIC)
        layer = Image.composite(Image.new("RGB", size, color), Image.new("RGB", size), m)
        out = ImageChops.add(out, layer)
    return out


def icon():
    w, h = 320 * SS, 176 * SS
    img = gradient((w, h), (34, 22, 70), (10, 14, 34))
    f = ImageFont.truetype(str(ROOT / "assets/fonts/NotoSans-SemiBold.ttf"), 39 * SS)
    mark = logo(124 * SS)
    img.paste(mark, (12 * SS, 26 * SS), mark)
    ImageDraw.Draw(img).text((142 * SS, 88 * SS), "JellyPS3", font=f, fill=(244, 242, 255), anchor="lm")
    return img.resize((320, 176), Image.LANCZOS)


def background():
    size = (1920, 1080)
    img = gradient(size, (22, 15, 46), (7, 10, 24))
    img = ImageChops.add(img, glow(size, [(1500, 420, 460, (58, 30, 120)), (1050, 1000, 420, (12, 44, 100))]))
    mark = logo(620)
    mark.putalpha(mark.getchannel("A").point(lambda v: v * 34 // 100))
    img.paste(mark, (1180, 200), mark)
    return img


out = ROOT / "assets/images"
out.mkdir(parents=True, exist_ok=True)
icon().save(out / "ICON0.PNG", optimize=True)
background().save(out / "PIC1.PNG", optimize=True)

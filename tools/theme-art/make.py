#!/usr/bin/env python3
"""Backgrounds and bezel parts of the built-in seasonal and comic themes.

Drawn from code (no outside artwork) as SVG and rasterised by ImageMagick:
    python3 tools/theme-art/make.py OUT_DIR
writes jingle.jpg and kapow.jpg (1920x1080; the theme compiler crops and
scales them per screen class around the theme's focus point) and the
in-game bezel parts (RetroArch patch 0019): jingle-frame.png and
kapow-frame.png (9-slice frames, borders of 14 px), jingle-tree.png and
kapow-burst.png (decorations of the side panels), kapow-dots.png (the
tiled matte).
"""
import math
import os
import random
import subprocess
import sys

W, H = 1920, 1080


def svg(body, defs="", w=W, h=H):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">'
            f'<defs>{defs}</defs>{body}</svg>')


def jingle_frame():
    """Evergreen rim with a gold line, rounded corners, a hole in the middle."""
    return svg('<rect x="1" y="1" width="62" height="62" rx="12" fill="none" stroke="#0e3b2c" stroke-width="12"/>'
               '<rect x="6" y="6" width="52" height="52" rx="8" fill="none" stroke="#e8c15a" stroke-width="2"/>'
               '<rect x="12.5" y="12.5" width="39" height="39" rx="3" fill="none" stroke="#06140f" stroke-width="1.5" opacity="0.8"/>',
               w=64, h=64)


def jingle_tree():
    """A pine with a gold star and warm lights."""
    r = random.Random(1224)
    b = ['<rect x="108" y="270" width="24" height="40" fill="#5a3a22"/>']
    for i, (y, w) in enumerate(((60, 70), (120, 110), (180, 150), (240, 190))):
        b.append(f'<polygon points="120,{y - 50} {120 - w / 2:.0f},{y + 30} {120 + w / 2:.0f},{y + 30}" fill="#1f6b48"/>')
        b.append(f'<polygon points="120,{y - 50} {120 - w / 2:.0f},{y + 30} {120 - w / 6:.0f},{y + 30}" fill="#2c8a5e" opacity="0.6"/>')
        b.append(f'<path d="M{120 - w / 2 + 6:.0f},{y + 26} q{w / 2 - 6:.0f},14 {w - 12:.0f},0" fill="none" stroke="#eef3f8" stroke-width="5" stroke-linecap="round"/>')
    for _ in range(18):
        y = r.uniform(40, 260)
        half = (y - 10) / 260 * 95
        x = 120 + r.uniform(-half, half) * 0.8
        col = r.choice(["#ffd166", "#ff6b6b", "#7fd1ff", "#fff1c1"])
        b.append(f'<circle cx="{x:.0f}" cy="{y:.0f}" r="9" fill="{col}" opacity="0.25"/><circle cx="{x:.0f}" cy="{y:.0f}" r="4" fill="{col}"/>')
    pts = " ".join(f"{120 + (22 if i % 2 == 0 else 9) * math.cos(-math.pi / 2 + math.pi * i / 5):.1f},"
                   f"{16 + (22 if i % 2 == 0 else 9) * math.sin(-math.pi / 2 + math.pi * i / 5):.1f}" for i in range(10))
    b.append(f'<polygon points="{pts}" fill="#ffd23f" stroke="#fff3c4" stroke-width="2"/>')
    return svg("".join(b), w=240, h=320)


def kapow_frame():
    """Thick ink outline with a yellow inner band, square corners."""
    return svg('<rect x="0" y="0" width="64" height="64" fill="#0b0918"/>'
               '<rect x="4" y="4" width="56" height="56" fill="#ffd23f"/>'
               '<rect x="10" y="10" width="44" height="44" fill="#0b0918"/>',
               w=64, h=64)


def kapow_burst():
    """A starburst with a lightning bolt."""
    pts = []
    for i in range(24):
        rr = 150 if i % 2 == 0 else 92
        a = math.pi * i / 12 + (0.05 if i % 3 == 0 else -0.04)
        pts.append(f"{160 + rr * math.cos(a):.0f},{160 + rr * math.sin(a):.0f}")
    p = " ".join(pts)
    return svg(f'<polygon points="{p}" fill="#0b0918" transform="translate(8,8)"/>'
               f'<polygon points="{p}" fill="#ff4d6d" stroke="#0b0918" stroke-width="7"/>'
               '<polygon points="178,70 112,176 152,176 134,252 212,132 168,132 196,70" fill="#ffd23f" stroke="#0b0918" stroke-width="7" stroke-linejoin="round"/>',
               w=330, h=330)


def kapow_dots():
    """A halftone tile: two offset dots on the page colour."""
    return svg('<rect width="24" height="24" fill="#191338"/>'
               '<circle cx="6" cy="6" r="3.2" fill="#e0367a" opacity="0.55"/>'
               '<circle cx="18" cy="18" r="3.2" fill="#e0367a" opacity="0.55"/>',
               w=24, h=24)


def jingle():
    """A snowy winter night: stars, falling snow, hills, pines, warm lights."""
    r = random.Random(2412)
    defs = ('<linearGradient id="sky" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0" stop-color="#081226"/><stop offset="0.6" stop-color="#0f2340"/>'
            '<stop offset="1" stop-color="#16324a"/></linearGradient>'
            '<radialGradient id="moon" cx="0.5" cy="0.5" r="0.5">'
            '<stop offset="0" stop-color="#fff6dc" stop-opacity="0.9"/>'
            '<stop offset="0.35" stop-color="#fff0c8" stop-opacity="0.35"/>'
            '<stop offset="1" stop-color="#fff0c8" stop-opacity="0"/></radialGradient>'
            '<linearGradient id="snow" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0" stop-color="#cfdceb"/><stop offset="1" stop-color="#8aa2bb"/></linearGradient>')
    b = [f'<rect width="{W}" height="{H}" fill="url(#sky)"/>',
         '<circle cx="1530" cy="210" r="260" fill="url(#moon)"/>',
         '<circle cx="1530" cy="210" r="62" fill="#fff8e6"/>']
    for _ in range(260):
        x, y = r.uniform(0, W), r.uniform(0, H * 0.62)
        s = r.choice([0.8, 1.0, 1.2, 1.6, 2.2])
        b.append(f'<circle cx="{x:.0f}" cy="{y:.0f}" r="{s}" fill="#ffffff" opacity="{r.uniform(0.35, 0.95):.2f}"/>')
    # Hills, far to near.
    for base, amp, col, seed in ((800, 60, "#5f7894", 1), (870, 70, "#8ea6bf", 2), (950, 50, "url(#snow)", 3)):
        rr = random.Random(seed)
        pts = []
        ph = rr.uniform(0, 6.28)
        for x in range(0, W + 40, 40):
            y = base - amp * (0.6 * math.sin(x / 260 + ph) + 0.4 * math.sin(x / 97 + ph * 2))
            pts.append(f"{x},{y:.0f}")
        b.append(f'<polygon points="0,{H} {" ".join(pts)} {W},{H}" fill="{col}"/>')
    # Pines on the middle hill.
    def pine(x, y, h, col):
        w = h * 0.42
        tiers = []
        for k in range(3):
            ty = y - h + k * h * 0.28
            tw = w * (0.55 + 0.25 * k)
            tiers.append(f'<polygon points="{x},{ty:.0f} {x - tw:.0f},{ty + h * 0.42:.0f} {x + tw:.0f},{ty + h * 0.42:.0f}" fill="{col}"/>')
        return f'<rect x="{x - h * 0.04:.0f}" y="{y - h * 0.12:.0f}" width="{h * 0.08:.0f}" height="{h * 0.14:.0f}" fill="#2b1d14"/>' + "".join(tiers)
    for x, h in ((120, 190), (230, 140), (330, 220), (1610, 210), (1720, 160), (1830, 240)):
        b.append(pine(x, 900, h, "#123d2e"))
        for _ in range(9):
            lx = x + r.uniform(-h * 0.3, h * 0.3)
            ly = 900 - r.uniform(h * 0.15, h * 0.85)
            col = r.choice(["#ffd166", "#ff6b6b", "#8be9fd", "#ffd166"])
            b.append(f'<circle cx="{lx:.0f}" cy="{ly:.0f}" r="4" fill="{col}"/>'
                     f'<circle cx="{lx:.0f}" cy="{ly:.0f}" r="11" fill="{col}" opacity="0.18"/>')
    # Falling snow over everything.
    for _ in range(520):
        x, y = r.uniform(0, W), r.uniform(0, H)
        s = r.choice([1.5, 2, 2.5, 3, 4, 5])
        b.append(f'<circle cx="{x:.0f}" cy="{y:.0f}" r="{s}" fill="#ffffff" opacity="{r.uniform(0.25, 0.8):.2f}"/>')
    return svg("".join(b), defs)


def kapow():
    """Comic-book page: a burst of rays, halftone dots, a few starbursts."""
    r = random.Random(1938)
    cx, cy = W * 0.5, H * 0.46
    defs = ('<radialGradient id="glow" cx="0.5" cy="0.46" r="0.75">'
            '<stop offset="0" stop-color="#3a1f6e"/><stop offset="1" stop-color="#120f2a"/></radialGradient>')
    b = [f'<rect width="{W}" height="{H}" fill="url(#glow)"/>']
    n = 28
    for i in range(0, n, 2):
        a0, a1 = 2 * math.pi * i / n, 2 * math.pi * (i + 1) / n
        R = 2400
        b.append(f'<polygon points="{cx:.0f},{cy:.0f} {cx + R * math.cos(a0):.0f},{cy + R * math.sin(a0):.0f} '
                 f'{cx + R * math.cos(a1):.0f},{cy + R * math.sin(a1):.0f}" fill="#2a1b55" opacity="0.75"/>')
    # Halftone: dots grow towards the corners.
    step = 26
    for y in range(0, H + step, step):
        for x in range(0, W + step, step):
            ox = x + (step / 2 if (y // step) % 2 else 0)
            d = math.hypot((ox - cx) / W, (y - cy) / H)
            rad = max(0.0, (d - 0.25) * 22)
            if rad > 0.6:
                b.append(f'<circle cx="{ox:.0f}" cy="{y}" r="{min(rad, 11):.1f}" fill="#e0367a" opacity="0.32"/>')
    def burst(x, y, R, col, k=12):
        pts = []
        for i in range(2 * k):
            rr = R if i % 2 == 0 else R * 0.58
            a = math.pi * i / k + r.uniform(-0.06, 0.06)
            pts.append(f"{x + rr * math.cos(a):.0f},{y + rr * math.sin(a):.0f}")
        return (f'<polygon points="{" ".join(pts)}" fill="#0b0918" transform="translate(9,9)"/>'
                f'<polygon points="{" ".join(pts)}" fill="{col}" stroke="#0b0918" stroke-width="6"/>')
    for x, y, R, col in ((150, 140, 110, "#ffd23f"), (1790, 960, 140, "#ff4d6d"), (1760, 130, 70, "#3ec7ff"),
                         (120, 950, 80, "#ffd23f")):
        b.append(burst(x, y, R, col))
    # Speed lines along the edges.
    for _ in range(40):
        y = r.uniform(0, H)
        side = r.choice([0, 1])
        L = r.uniform(80, 260)
        x0 = 0 if side == 0 else W - L
        b.append(f'<rect x="{x0:.0f}" y="{y:.0f}" width="{L:.0f}" height="3" fill="#ffffff" opacity="0.10"/>')
    return svg("".join(b), defs)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    for name, f in (("jingle", jingle), ("kapow", kapow)):
        src = os.path.join(out, f"{name}.svg")
        with open(src, "w") as fh:
            fh.write(f())
        subprocess.run(["magick", "-density", "96", src, "-quality", "90", os.path.join(out, f"{name}.jpg")], check=True)
        os.remove(src)
    for name, f in (("jingle-frame", jingle_frame), ("jingle-tree", jingle_tree), ("kapow-frame", kapow_frame),
                    ("kapow-burst", kapow_burst), ("kapow-dots", kapow_dots)):
        src = os.path.join(out, f"{name}.svg")
        with open(src, "w") as fh:
            fh.write(f())
        subprocess.run(["magick", "-background", "none", "-density", "96", src, "-strip",
                        os.path.join(out, f"{name}.png")], check=True)
        os.remove(src)


if __name__ == "__main__":
    main()

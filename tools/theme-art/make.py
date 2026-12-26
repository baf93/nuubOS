#!/usr/bin/env python3
"""Backgrounds and bezel parts of the built-in seasonal and comic themes.

Drawn from code (no outside artwork) as SVG and rasterised by ImageMagick:
    python3 tools/theme-art/make.py OUT_DIR
writes jingle.jpg and kapow.jpg (1920x1080; the theme compiler crops and
scales them per screen class around the theme's focus point) and the
in-game bezel parts (RetroArch patch 0019): jingle-frame.png and
kapow-frame.png (9-slice frames, borders of 14 px), jingle-tree.png,
jingle-snowman.png, kapow-burst.png and kapow-bang.png (beside the game),
jingle-night.png and kapow-dots.png (tiled over the gradient),
jingle-lights.png, jingle-drift.png, kapow-fade.png and kapow-city.png
(repeated along the top and the bottom), and the comic game cards' parts: kapow-halftone.png (a
transparent dot tile over covers) and kapow-pow.png (the focused card's
sticker, its word set in the theme's own Comic Neue); for Cartridge:
cartridge.jpg (dark ribbed console plastic) and cartridge-shell.png
(a generic cartridge shell, the cover goes on its label: game_card.window
11/12/78/78 % on a card of aspect 0.75); for Jingle's Home: jingle-garland.png, jingle-bow.png (the
focused card's sticker), jingle-snow.png (a flake tile over covers); for
Kapow's Home: kapow-bubble.png (a speech balloon); for Lounge:
lounge-<system>.jpg (one picture per system in its registry colour); for
Terminal: terminal-scan.png (scanlines over covers); and THEME-bezel-*.png,
the borders of Terminal, Gazette, Lounge and Cartridge ("make.py OUT_DIR
bezels" draws only these).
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
               '<rect x="12.5" y="12.5" width="39" height="39" rx="3" fill="none" stroke="#06140f" stroke-width="1.5" opacity="0.8"/>'
               # holly in the corners: two leaves, a berry
               + "".join(f'<g transform="translate({x},{y}) scale({sx},{sy})">'
                         '<path d="M0,-5 Q7,-7 11,-2 Q6,1 0,-1 Z" fill="#2f9c68"/><path d="M-5,0 Q-7,7 -2,11 Q1,6 -1,0 Z" fill="#2f9c68"/>'
                         '<circle cx="-1" cy="-1" r="4.2" fill="#d62839"/><circle cx="-2.3" cy="-2.3" r="1.3" fill="#ffb3b3"/></g>'
                         for x, y, sx, sy in ((6, 6, .7, .7), (58, 6, -.7, .7), (6, 58, .7, -.7), (58, 58, -.7, -.7))),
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
    # the presents under it
    for x, y, w, h, box, band in ((14, 262, 62, 50, "#d62839", "#ffd166"), (158, 252, 70, 60, "#3a86c8", "#f4f7fb"),
                                  (66, 282, 40, 30, "#ffd166", "#d62839")):
        b.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="4" fill="{box}"/>'
                 f'<rect x="{x}" y="{y}" width="{w}" height="{h * 0.24:.0f}" rx="3" fill="#ffffff" opacity="0.18"/>'
                 f'<rect x="{x + w / 2 - 5:.0f}" y="{y}" width="10" height="{h}" fill="{band}"/>'
                 f'<path d="M{x + w / 2:.0f},{y} q-20,-20 -22,-4 q2,8 22,4 q20,-20 22,-4 q-2,8 -22,4" fill="{band}"/>')
    return svg("".join(b), w=240, h=320)


def jingle_snowman():
    """The tree's friend on the other side of the game."""
    return svg('<ellipse cx="120" cy="238" rx="82" ry="74" fill="#f4f8fc"/><path d="M60,262 a82,74 0 0 0 138,-30 q-20,70 -138,30" fill="#c5d6e8"/>'
               '<path d="M52,206 L14,170 M26,182 L10,186 M26,182 L24,164 M188,206 L226,170 M214,182 L230,186 M214,182 L216,164" '
               'fill="none" stroke="#5a3a22" stroke-width="7" stroke-linecap="round"/>'
               '<circle cx="120" cy="124" r="54" fill="#f4f8fc"/><path d="M84,150 a54,54 0 0 0 88,-10 q-20,40 -88,10" fill="#c5d6e8"/>'
               '<rect x="82" y="22" width="76" height="52" rx="6" fill="#232a36"/><rect x="60" y="68" width="120" height="13" rx="6" fill="#232a36"/>'
               '<rect x="82" y="54" width="76" height="14" fill="#d62839"/>'
               '<circle cx="102" cy="112" r="6.5" fill="#232a36"/><circle cx="138" cy="112" r="6.5" fill="#232a36"/>'
               '<polygon points="118,122 118,136 164,134" fill="#ff8c42"/>'
               '<path d="M96,146 Q118,162 140,150" fill="none" stroke="#232a36" stroke-width="5" stroke-linecap="round" stroke-dasharray="1 10"/>'
               '<path d="M70,164 Q120,196 170,164 L174,182 Q120,214 66,182 Z" fill="#d62839"/><path d="M146,186 L176,180 L188,246 L160,250 Z" fill="#b51d2e"/>'
               '<path d="M159,238 L187,234" stroke="#ffd166" stroke-width="7"/>'
               '<circle cx="112" cy="222" r="6" fill="#232a36"/><circle cx="112" cy="250" r="6" fill="#232a36"/><circle cx="112" cy="278" r="6" fill="#232a36"/>',
               w=240, h=320)


def jingle_night():
    """Falling snow over the night's gradient, a tile."""
    r = random.Random(2412)
    b = []
    for i in range(34):
        x, y, s = r.uniform(8, 232), r.uniform(8, 232), r.choice((1.1, 1.5, 2.0, 2.6))
        b.append(f'<circle cx="{x:.0f}" cy="{y:.0f}" r="{s}" fill="#ffffff" opacity="{0.25 + s * 0.2:.2f}"/>')
    for x, y, s in ((52, 60, 8), (168, 120, 10), (92, 190, 7)):
        arm = "".join(f'M{x},{y} L{x + s * math.cos(math.pi * k / 3):.1f},{y + s * math.sin(math.pi * k / 3):.1f} ' for k in range(6))
        b.append(f'<path d="{arm}" stroke="#dcecff" stroke-width="1.6" stroke-linecap="round" opacity="0.6"/>')
    return svg("".join(b), w=240, h=240)


def jingle_lights():
    """One swag of lights, repeated along the top."""
    b = ['<path d="M-160,6 Q-80,58 0,6 Q80,58 160,6 Q240,58 320,6 Q400,58 480,6" fill="none" stroke="#1f5a3e" stroke-width="5"/>']
    cols = ["#ffd166", "#ff6b6b", "#7fd1ff", "#9be38f"]
    for i in range(8):
        x = 20 + i * 40
        y = 6 + 26 * math.sin(math.pi * ((x % 160) / 160))
        c = cols[i % 4]
        b.append(f'<circle cx="{x}" cy="{y + 13:.0f}" r="17" fill="{c}" opacity="0.22"/><rect x="{x - 4}" y="{y - 2:.0f}" width="8" height="8" rx="2" fill="#2d3b33"/>'
                 f'<ellipse cx="{x}" cy="{y + 14:.0f}" rx="7" ry="10" fill="{c}"/><ellipse cx="{x - 2}" cy="{y + 10:.0f}" rx="2" ry="3.4" fill="#ffffff" opacity="0.7"/>')
    return svg("".join(b), w=320, h=64)


def jingle_drift():
    """Snow on the ground, far pines behind it, repeated along the bottom."""
    b = []
    for x, h in ((40, 58), (84, 40), (190, 50), (268, 66), (312, 44), (420, 54)):
        for k in range(3):
            y = 90 - h + k * h * 0.26
            w = h * (0.22 + 0.13 * k)
            b.append(f'<polygon points="{x},{y - h * 0.12:.0f} {x - w:.0f},{y + h * 0.36:.0f} {x + w:.0f},{y + h * 0.36:.0f}" fill="#1b4a4a"/>')
    b.append('<path d="M0,74 Q60,52 120,72 T240,74 T360,72 T480,74 V110 H0 Z" fill="#b9cde2"/>'
             '<path d="M0,88 Q80,66 160,86 T320,88 T480,88 V110 H0 Z" fill="#f1f6fb"/>')
    return svg("".join(b), w=480, h=110)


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
    """A halftone tile: two offset dots, transparent (over the gradient)."""
    return svg('<circle cx="6" cy="6" r="3.2" fill="#e0367a" opacity="0.55"/>'
               '<circle cx="18" cy="18" r="3.2" fill="#e0367a" opacity="0.55"/>',
               w=24, h=24)


def kapow_fade():
    """The halftone of a comic's sky: dots that shrink on their way down."""
    b = []
    for row in range(6):
        for x in range(-1, 5):
            rr = 9.4 - row * 1.55
            b.append(f'<circle cx="{x * 16 + (8 if row % 2 else 0)}" cy="{row * 12 + 2}" r="{rr:.1f}" fill="#ffd23f"/>')
    return svg("".join(b), w=48, h=72)


def kapow_city():
    """A city at night in ink, lit windows, repeated along the bottom."""
    r = random.Random(1938)
    b, x = [], 0
    for w, h in ((58, 96), (44, 62), (70, 118), (40, 78), (62, 54), (52, 104), (74, 72), (40, 128), (40, 60)):
        top = 140 - h
        b.append(f'<rect x="{x}" y="{top}" width="{w}" height="{h}" fill="#0b0918"/><rect x="{x}" y="{top}" width="{w}" height="4" fill="#ff4d6d"/>')
        for wy in range(top + 14, 134, 16):
            for wx in range(x + 8, x + w - 10, 13):
                if r.random() < 0.55:
                    b.append(f'<rect x="{wx}" y="{wy}" width="7" height="9" fill="#ffd23f" opacity="{r.choice((1, 1, 0.55))}"/>')
        x += w
    b.append('<path d="M149,22 V4 M392,12 V0" stroke="#0b0918" stroke-width="5"/>')
    return svg("".join(b), w=480, h=140)


def kapow_halftone():
    """Transparent halftone tile: ink dots over the cover art."""
    return svg('<circle cx="3" cy="3" r="1.25" fill="#0b0918" opacity="0.30"/>'
               '<circle cx="9" cy="9" r="1.25" fill="#0b0918" opacity="0.30"/>',
               w=12, h=12)


def kapow_pow():
    """Starburst for the focused card; the word is added by main()."""
    r = random.Random(77)
    pts = []
    for i in range(28):
        rr = 150 if i % 2 == 0 else 104
        rr *= r.uniform(0.9, 1.08)
        a = math.pi * i / 14
        pts.append(f"{170 + rr * math.cos(a):.0f},{170 + rr * math.sin(a):.0f}")
    p = " ".join(pts)
    return svg(f'<polygon points="{p}" fill="#0b0918" transform="translate(10,10)"/>'
               f'<polygon points="{p}" fill="#ffd23f" stroke="#0b0918" stroke-width="8" stroke-linejoin="round"/>',
               w=350, h=350)


def cartridge_shell():
    """A generic game cartridge, portrait like a box: grey shell with the
    top-right corner cut, grip ridges, a label recess with the card's own
    proportions (game_card.window 11/12/78/78 % on aspect 0.75: the cover
    is cropped once, to the card), a notch at the bottom edge."""
    w, h = 400, 533
    body = ('M 20 0 H 330 L 400 70 V 503 Q 400 533 370 533 H 262 V 516 H 138 V 533 H 30 Q 0 533 0 503 V 20 Q 0 0 20 0 Z')
    ridges = "".join(f'<rect x="{56 + i * 22}" y="14" width="10" height="36" rx="4" fill="#5b616e"/>' for i in range(11))
    return svg('<defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1">'
               '<stop offset="0" stop-color="#a3aab6"/><stop offset="1" stop-color="#6a717f"/></linearGradient></defs>'
               f'<path d="{body}" fill="url(#g)" stroke="#262a31" stroke-width="6" stroke-linejoin="round"/>'
               f'{ridges}'
               '<rect x="40" y="60" width="320" height="424" rx="10" fill="none" stroke="#2a2e36" stroke-width="5"/>'
               '<rect x="44" y="64" width="312" height="416" rx="8" fill="#353a44"/>'
               '<rect x="160" y="494" width="80" height="12" rx="5" fill="#4b515c"/>',
               w=w, h=h)


def cartridge():
    """Dark console plastic: fine horizontal ribs over the whole page (no
    shelf band that a list would have to line up with), a soft sheen and a
    vignette."""
    defs = ('<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0" stop-color="#1d2028"/><stop offset="1" stop-color="#0c0e12"/></linearGradient>'
            '<radialGradient id="sheen" cx="0.3" cy="0.15" r="0.9">'
            '<stop offset="0" stop-color="#ffffff" stop-opacity="0.07"/><stop offset="1" stop-color="#ffffff" stop-opacity="0"/></radialGradient>'
            '<radialGradient id="vig" cx="0.5" cy="0.5" r="0.75">'
            '<stop offset="0.6" stop-color="#000000" stop-opacity="0"/><stop offset="1" stop-color="#000000" stop-opacity="0.45"/></radialGradient>')
    b = [f'<rect width="{W}" height="{H}" fill="url(#bg)"/>']
    for y in range(0, H, 8):
        b.append(f'<rect x="0" y="{y}" width="{W}" height="1" fill="#ffffff" opacity="0.025"/>')
        b.append(f'<rect x="0" y="{y + 1}" width="{W}" height="1" fill="#000000" opacity="0.18"/>')
    b.append(f'<rect width="{W}" height="{H}" fill="url(#sheen)"/>')
    b.append(f'<rect width="{W}" height="{H}" fill="url(#vig)"/>')
    return svg("".join(b), defs)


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
    """Comic-book page: a burst of rays, halftone dots, speed lines."""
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
    # No starbursts on the page (2026-12-24): in the corners every screen
    # shape covered them by half with cards and bars; the comic look is the
    # balloon, the POW sticker and the halftone.
    # Speed lines along the edges.
    for _ in range(40):
        y = r.uniform(0, H)
        side = r.choice([0, 1])
        L = r.uniform(80, 260)
        x0 = 0 if side == 0 else W - L
        b.append(f'<rect x="{x0:.0f}" y="{y:.0f}" width="{L:.0f}" height="3" fill="#ffffff" opacity="0.10"/>')
    return svg("".join(b), defs)


# Lounge: one soft picture per system, from the registry's colour
# (package/nuubos/nuubos-library/src/systems.conf), no artwork of the system.
LOUNGE = {
    "nes": "#c8323c", "snes": "#6b5bc4", "n64": "#2a8f4a", "gb": "#7c8a3a", "gbc": "#8a3fb8", "gba": "#4b3fb0",
    "nds": "#8c9198", "mastersystem": "#c22a2a", "megadrive": "#1f4fa8", "gamegear": "#2f3a46", "saturn": "#5a5f6a",
    "dreamcast": "#e06a1f", "psx": "#3d6fb8", "psp": "#2c2f36", "pcengine": "#d0532b", "neogeo": "#b8952a",
    "arcade": "#c43a7a", "pico8": "#ff004d", "ports": "#e0a030",
}


def lounge(colour, seed):
    """Dim room light in the system's colour: a glow, soft discs, a floor."""
    r = random.Random(seed)
    w, h = 1280, 720
    defs = (f'<radialGradient id="g" cx="0.72" cy="0.38" r="0.75"><stop offset="0" stop-color="{colour}" stop-opacity="0.85"/>'
            f'<stop offset="0.55" stop-color="{colour}" stop-opacity="0.22"/><stop offset="1" stop-color="#07070c" stop-opacity="0"/></radialGradient>'
            '<linearGradient id="f" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#000" stop-opacity="0"/>'
            '<stop offset="1" stop-color="#000" stop-opacity="0.7"/></linearGradient>'
            '<filter id="b"><feGaussianBlur stdDeviation="28"/></filter>')
    b = [f'<rect width="{w}" height="{h}" fill="#07070c"/>', f'<rect width="{w}" height="{h}" fill="url(#g)"/>']
    for _ in range(9):
        x, y, rr = r.uniform(420, 1240), r.uniform(60, 520), r.uniform(40, 150)
        b.append(f'<circle cx="{x:.0f}" cy="{y:.0f}" r="{rr:.0f}" fill="{colour}" opacity="{r.uniform(0.12, 0.35):.2f}" filter="url(#b)"/>')
    for _ in range(26):
        x, y = r.uniform(380, 1270), r.uniform(20, 600)
        b.append(f'<circle cx="{x:.0f}" cy="{y:.0f}" r="{r.uniform(1.5, 4):.1f}" fill="#ffffff" opacity="{r.uniform(0.15, 0.5):.2f}"/>')
    b.append(f'<rect y="{h * 0.55:.0f}" width="{w}" height="{h * 0.45:.0f}" fill="url(#f)"/>')
    return svg("".join(b), defs, w=w, h=h)


def jingle_garland():
    """A strand of warm lights for the top of Home (transparent). As wide as its
    band on a TV (1920 x 85, fit cover): the other screens cut its ends. At
    1280 it ended before the sides of a TV (user, 2026-12-26)."""
    r = random.Random(1225)
    w, h = 2080, 90
    b = [f'<path d="M0,18 Q160,70 320,22 T640,22 T960,22 T1280,22 T1600,22 T1920,22 T2240,22" fill="none" stroke="#1f5a3e" stroke-width="7"/>']
    for i in range(w // 40 + 1):
        x = i * 40
        seg = (x % 320) / 320
        y = 20 + 46 * math.sin(math.pi * seg) * 0.95
        col = r.choice(["#ffd166", "#ff6b6b", "#7fd1ff", "#9be38f", "#fff1c1"])
        b.append(f'<circle cx="{x:.0f}" cy="{y + 12:.0f}" r="16" fill="{col}" opacity="0.22"/>'
                 f'<rect x="{x - 4:.0f}" y="{y - 2:.0f}" width="8" height="8" rx="2" fill="#2d3b33"/>'
                 f'<ellipse cx="{x:.0f}" cy="{y + 12:.0f}" rx="7" ry="10" fill="{col}"/>')
    return svg("".join(b), w=w, h=h)


def jingle_bow():
    """A red ribbon bow: the focused card's sticker."""
    return svg('<path d="M80,78 C40,30 8,40 14,74 C20,104 56,96 80,82 Z" fill="#d62839" stroke="#7a0f1c" stroke-width="5"/>'
               '<path d="M80,78 C120,30 152,40 146,74 C140,104 104,96 80,82 Z" fill="#d62839" stroke="#7a0f1c" stroke-width="5"/>'
               '<path d="M74,86 L52,150 L70,140 L78,156 L86,90 Z" fill="#b51d2e" stroke="#7a0f1c" stroke-width="4"/>'
               '<path d="M86,86 L108,150 L90,140 L82,156 L74,90 Z" fill="#c92334" stroke="#7a0f1c" stroke-width="4"/>'
               '<circle cx="80" cy="80" r="15" fill="#e63946" stroke="#7a0f1c" stroke-width="5"/>'
               '<path d="M30,62 C40,52 56,56 66,70" fill="none" stroke="#ff8a8a" stroke-width="4" stroke-linecap="round"/>',
               w=160, h=160)


def jingle_snow():
    """Transparent tile of a few snowflakes over the covers."""
    r = random.Random(1226)
    b = []
    for _ in range(5):
        x, y = r.uniform(4, 60), r.uniform(4, 60)
        b.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{r.uniform(0.9, 1.8):.1f}" fill="#ffffff" opacity="0.55"/>')
    return svg("".join(b), w=64, h=64)


def kapow_bubble():
    """A speech balloon with its tail (stretched over a text part)."""
    return svg('<path d="M40,8 H560 Q592,8 592,40 V128 Q592,160 560,160 H150 L96,212 L108,160 H40 Q8,160 8,128 V40 Q8,8 40,8 Z" '
               'fill="#ffffff" stroke="#0b0918" stroke-width="8" stroke-linejoin="round"/>', w=600, h=220)


def terminal_scan():
    """Scanlines over the covers (transparent tile)."""
    return svg('<rect y="0" width="4" height="1" fill="#000" opacity="0.38"/><rect y="2" width="4" height="1" fill="#000" opacity="0.18"/>', w=4, h=4)


def terminal_lines():
    """Scanlines and a faint grid, white: the bezel's tint colours them."""
    return svg("".join(f'<rect y="{y}" width="48" height="1.4" fill="#fff" opacity="0.10"/>' for y in range(0, 48, 4))
               + '<path d="M0,24 H48 M24,0 V48" stroke="#fff" stroke-width="1" opacity="0.13"/>', w=48, h=48)


def terminal_frame():
    return svg('<rect width="64" height="64" fill="#000"/><rect x="3" y="3" width="58" height="58" fill="none" stroke="#fff" stroke-width="2" opacity="0.45"/>'
               '<rect x="9" y="9" width="46" height="46" fill="none" stroke="#fff" stroke-width="2"/>'
               + "".join(f'<rect x="{x}" y="{y}" width="8" height="8" fill="#fff"/>' for x in (1, 55) for y in (1, 55)), w=64, h=64)


def pixels(rows, size, x0=0, y0=0):
    return "".join(f'<rect x="{x0 + x * size}" y="{y0 + y * size}" width="{size + .3}" height="{size + .3}" fill="#fff" opacity="{1 if c == "#" else 0.45}"/>'
                   for y, row in enumerate(rows) for x, c in enumerate(row) if c != ".")


def terminal_ruler():
    """A ruler of dashes along the top."""
    return svg('<rect y="4" width="160" height="3" fill="#fff"/>' + "".join(
        f'<rect x="{x}" y="7" width="3" height="{22 if x == 0 else 14 if x == 80 else 8}" fill="#fff" opacity="{1 if x % 80 == 0 else 0.6}"/>'
        for x in range(0, 160, 16)), w=160, h=34)


def terminal_bars():
    """The level meter of a machine that works at night."""
    r = random.Random(1983)
    b = []
    for i in range(20):
        n = r.randint(1, 7)
        for k in range(n):
            b.append(f'<rect x="{i * 16 + 2}" y="{88 - k * 12}" width="12" height="9" fill="#fff" opacity="{0.9 if k == n - 1 else 0.38}"/>')
    return svg("".join(b) + '<rect y="98" width="320" height="2" fill="#fff"/>', w=320, h=100)


def terminal_cat():
    """The machine's cat."""
    return svg(pixels(("#..........#", "##........##", "###.####.###", "############", "##..####..##", "##+.####+.##", "############", "####+##+####",
                       ".####++####.", "..########..", "...######..."), 20, 10, 10), w=260, h=240)


def terminal_screen():
    """A terminal with its prompt."""
    return svg(pixels(("##############", "#............#", "#.#..........#", "#..#.........#", "#...#........#", "#..#.........#", "#.#..+++++...#",
                       "#............#", "##############", ".....####.....", "..##########.."), 18, 4, 20), w=260, h=240)


def gazette_print():
    """Columns of small print, too small to be read."""
    r = random.Random(1888)
    b = []
    for c in (6, 126):
        b.append(f'<rect x="{c}" y="8" width="{r.randint(70, 100)}" height="7" fill="#1d1a16" opacity="0.30"/>')
        for k in range(19):
            w = 108 if k % 6 != 5 else r.randint(40, 80)
            b.append(f'<rect x="{c}" y="{23 + k * 8}" width="{w}" height="2.6" fill="#1d1a16" opacity="0.15"/>')
    b.append('<path d="M120,4 V176 M240,4 V176" stroke="#1d1a16" stroke-width="1" opacity="0.22"/>')
    return svg("".join(b), w=240, h=180)


def gazette_frame():
    """A photograph's margin on the page, a thin and a thick rule."""
    return svg('<rect width="64" height="64" fill="#fffdf8"/><rect x="1" y="1" width="62" height="62" fill="none" stroke="#1d1a16" stroke-width="1.2"/>'
               '<rect x="5.5" y="5.5" width="53" height="53" fill="none" stroke="#1d1a16" stroke-width="3"/>', w=64, h=64)


def gazette_rule(low):
    """The head and the foot of the page: rules with a row of diamonds."""
    y = 0 if not low else 6
    b = [f'<rect width="240" height="40" y="{y}" fill="#f3eee4"/><rect y="{y + 4}" width="240" height="4" fill="#1d1a16"/><rect y="{y + 11}" width="240" height="1.4" fill="#1d1a16"/>'
         f'<rect y="{y + 30}" width="240" height="1.4" fill="#1d1a16"/>']
    for i in range(12):
        x = 10 + i * 20
        b.append(f'<path d="M{x},{y + 15} l5,6 l-5,6 l-5,-6 Z" fill="{"#1d1a16" if i % 2 == 0 else "none"}" stroke="#1d1a16" stroke-width="1.2"/>')
    return svg("".join(b), w=240, h=40)


def gazette_box(body):
    hatch = "".join(f'<path d="M14,{y} H226" stroke="#1d1a16" stroke-width="1" opacity="0.28"/>' for y in range(20, 226, 6))
    return svg('<rect x="4" y="4" width="232" height="232" fill="#fffdf8" stroke="#1d1a16" stroke-width="5"/>'
               f'<rect x="13" y="13" width="214" height="214" fill="none" stroke="#1d1a16" stroke-width="1.5"/>{hatch}{body}', w=240, h=240)


def gazette_cup():
    """An engraving: the morning coffee."""
    lines = "".join(f'<path d="M{x},118 q{(x - 112) * 0.02:.1f},40 {(112 - x) * 0.22:.0f},70" fill="none" stroke="#1d1a16" stroke-width="2"/>' for x in range(130, 164, 7))
    return gazette_box('<ellipse cx="112" cy="198" rx="86" ry="14" fill="#fffdf8" stroke="#1d1a16" stroke-width="4"/>'
                       '<path d="M160,122 q44,-4 36,30 q-8,28 -48,22" fill="none" stroke="#1d1a16" stroke-width="13"/><path d="M160,122 q44,-4 36,30 q-8,28 -48,22" fill="none" stroke="#fffdf8" stroke-width="5"/>'
                       '<path d="M52,108 H172 Q170,192 112,194 Q54,192 52,108 Z" fill="#fffdf8" stroke="#1d1a16" stroke-width="5"/>'
                       f'{lines}<ellipse cx="112" cy="108" rx="60" ry="13" fill="#1d1a16"/>'
                       '<path d="M88,84 q-14,-16 0,-30 q12,-12 2,-24 M118,84 q-14,-16 0,-30 q12,-12 2,-24" fill="none" stroke="#1d1a16" stroke-width="5" stroke-linecap="round"/>')


def gazette_quill():
    """An engraving: quill and ink."""
    barbs = "".join(f'<path d="M{118 + k * 9},{128 - k * 12} l-20,-8 M{118 + k * 9},{128 - k * 12} l12,14" stroke="#1d1a16" stroke-width="2"/>' for k in range(1, 8))
    return gazette_box('<path d="M108,142 Q92,70 206,28 Q208,112 120,140 Z" fill="#fffdf8" stroke="#1d1a16" stroke-width="4"/>'
                       f'{barbs}<path d="M98,166 Q140,104 200,34" fill="none" stroke="#1d1a16" stroke-width="4"/>'
                       '<path d="M62,152 H134 V164 Q160,172 160,206 H36 Q36,172 62,164 Z" fill="#1d1a16"/><rect x="56" y="140" width="84" height="16" rx="4" fill="#fffdf8" stroke="#1d1a16" stroke-width="4"/>'
                       '<rect x="66" y="180" width="64" height="16" fill="#fffdf8"/><path d="M72,188 H124" stroke="#1d1a16" stroke-width="2"/>')


def lounge_paper():
    """Wallpaper, just seen."""
    return svg('<path d="M30,2 Q50,20 30,38 Q10,20 30,2 Z M0,32 Q20,50 0,68 M60,32 Q40,50 60,68 M0,32 Q-20,50 0,68" fill="none" stroke="#fff" stroke-width="1.6" opacity="0.10"/>'
               '<path d="M30,2 Q50,20 30,38 Q10,20 30,2 Z" transform="translate(-30,30)" fill="#fff" opacity="0.045"/>'
               '<path d="M30,2 Q50,20 30,38 Q10,20 30,2 Z" transform="translate(30,30)" fill="#fff" opacity="0.045"/>', w=60, h=60)


def lounge_frame():
    """The cabinet of the television: wood and a brass line."""
    return svg('<rect width="64" height="64" rx="7" fill="#3b2417"/><rect x="1.5" y="1.5" width="61" height="61" rx="6" fill="none" stroke="#6b452b" stroke-width="3"/>'
               '<rect x="9" y="9" width="46" height="46" rx="3" fill="#0b0808" stroke="#c99a4b" stroke-width="2"/>', w=64, h=64)


def lounge_floor():
    """The skirting board and the wooden floor."""
    r = random.Random(70)
    b = ['<rect width="480" height="14" fill="#2a1a12"/><rect width="480" height="3" fill="#5b3b27"/><rect y="14" width="480" height="66" fill="#4a2d1c"/>']
    for k, (y, h) in enumerate(((14, 14), (28, 20), (48, 32))):
        b.append(f'<rect y="{y}" width="480" height="1.6" fill="#1d110a"/>')
        for i in range(3):
            x = (i * 160 + k * 60) % 480
            b.append(f'<rect x="{x}" y="{y}" width="1.8" height="{h}" fill="#1d110a"/>'
                     f'<rect x="{x + 2}" y="{y + 1.6}" width="{r.randint(60, 150)}" height="{h - 1.6}" fill="#fff" opacity="{r.uniform(0.02, 0.07):.2f}"/>')
    return svg("".join(b), w=480, h=80)


def lounge_lamp():
    """A floor lamp that is on."""
    return svg('<circle cx="120" cy="92" r="118" fill="url(#g)"/><polygon points="70,120 170,120 226,360 14,360" fill="url(#h)"/>'
               '<rect x="116" y="110" width="8" height="236" fill="#c99a4b"/><ellipse cx="120" cy="348" rx="42" ry="9" fill="#8a6428"/><ellipse cx="120" cy="345" rx="42" ry="8" fill="#c99a4b"/>'
               '<polygon points="88,44 152,44 184,124 56,124" fill="#ffe0a3"/><polygon points="88,44 108,44 92,124 56,124" fill="#fff4d8"/><polygon points="140,44 152,44 184,124 160,124" fill="#eab865"/>'
               '<rect x="86" y="40" width="68" height="6" fill="#c99a4b"/><rect x="54" y="121" width="132" height="6" fill="#c99a4b"/>'
               '<path d="M146,127 V158" stroke="#c99a4b" stroke-width="2"/><circle cx="146" cy="161" r="4" fill="#c99a4b"/>',
               '<radialGradient id="g"><stop offset="0.2" stop-color="#ffd98a" stop-opacity="0.42"/><stop offset="1" stop-color="#ffd98a" stop-opacity="0"/></radialGradient>'
               '<linearGradient id="h" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffd98a" stop-opacity="0.22"/><stop offset="1" stop-color="#ffd98a" stop-opacity="0"/></linearGradient>',
               w=240, h=360)


def lounge_plant():
    """The plant beside the television."""
    b = []
    for i, (a, l) in enumerate(((-74, 118), (74, 118), (-50, 168), (50, 168), (-24, 206), (24, 206), (0, 226), (-62, 78), (62, 78))):
        c = ("#2f7d4f", "#266743", "#3b9561")[i % 3]
        b.append(f'<g transform="translate(120,262) rotate({a})"><path d="M0,0 Q-26,{-l * 0.55:.0f} 0,{-l} Q26,{-l * 0.55:.0f} 0,0 Z" fill="{c}"/>'
                 f'<path d="M0,-6 V{-l + 12}" stroke="#8fd1a3" stroke-width="2" opacity="0.55"/></g>')
    return svg("".join(b) + '<polygon points="70,256 170,256 156,354 84,354" fill="#c0623a"/><polygon points="70,256 98,256 104,354 84,354" fill="#d97a50"/>'
               '<rect x="62" y="246" width="116" height="20" rx="4" fill="#d97a50"/><rect x="62" y="262" width="116" height="4" fill="#8f4526"/>', w=240, h=360)


def cartridge_ribs():
    """The ridges of a console's lid."""
    return svg('<rect width="24" height="24" fill="#000" opacity="0.10"/><rect x="0" width="3" height="24" fill="#000" opacity="0.34"/><rect x="3" width="2" height="24" fill="#fff" opacity="0.07"/>', w=24, h=24)


def cartridge_frame():
    """A recess in moulded plastic with a screw in every corner."""
    return svg('<rect width="64" height="64" rx="6" fill="#3a404b"/><rect x="1" y="1" width="62" height="62" rx="5" fill="none" stroke="#5a6270" stroke-width="2"/>'
               '<rect x="11" y="11" width="42" height="42" rx="2" fill="#07080a" stroke="#1b1e24" stroke-width="3"/>'
               + "".join(f'<circle cx="{x}" cy="{y}" r="3.4" fill="#8b94a3"/><path d="M{x - 2.2},{y} h4.4 M{x},{y - 2.2} v4.4" stroke="#2a2f38" stroke-width="1.1"/>' for x in (6, 58) for y in (6, 58)), w=64, h=64)


def cartridge_vents():
    """The cooling slots at the top of the console."""
    return svg('<rect width="120" height="40" fill="#2b303a"/><rect y="38" width="120" height="2" fill="#0a0b0e"/>'
               + "".join(f'<rect x="{x}" y="8" width="12" height="22" rx="6" fill="#0a0b0e"/><path d="M{x + 1},30 q5,3 10,0" stroke="#59616f" stroke-width="1.6" fill="none"/>' for x in range(4, 120, 20)), w=120, h=40)


def cartridge_slot():
    """The slot: gold contacts in the dark."""
    return svg('<rect width="160" height="60" fill="#0a0b0e"/><rect width="160" height="6" fill="#4a5260"/><rect y="6" width="160" height="5" fill="#1b1e24"/>'
               + "".join(f'<rect x="{x}" y="18" width="10" height="32" rx="2" fill="#d9a441"/><rect x="{x + 1.5}" y="19" width="3" height="30" rx="1" fill="#ffe2a0"/>' for x in range(3, 160, 16))
               + '<rect y="54" width="160" height="6" fill="#2b303a"/>', w=160, h=60)


def cartridge_game(body, top, low, art):
    """A cartridge with a picture on its label."""
    return svg(f'<path d="M22,20 H54 V8 H186 V20 H218 Q230,20 230,32 V286 H206 V312 H34 V286 H10 V32 Q10,20 22,20 Z" fill="{body}"/>'
               '<path d="M22,20 H54 V8 H186 V20 H218 Q230,20 230,32 V38 H10 V32 Q10,20 22,20 Z" fill="#fff" opacity="0.18"/>'
               + "".join(f'<rect x="{x}" y="{y}" width="14" height="4" rx="2" fill="#000" opacity="0.35"/>' for x in (17, 209) for y in range(60, 240, 12))
               + f'<rect x="38" y="46" width="164" height="190" rx="8" fill="#0a0b0e" opacity="0.45"/><rect x="42" y="50" width="156" height="182" rx="6" fill="{top}"/>'
               f'<path d="M42,170 H198 V226 Q198,232 192,232 H48 Q42,232 42,226 Z" fill="{low}"/>{art}'
               '<path d="M104,254 H136 L120,274 Z" fill="#000" opacity="0.35"/>', w=240, h=320)


def cartridge_rocket():
    stars = "".join(f'<circle cx="{x}" cy="{y}" r="{q}" fill="#fff"/>' for x, y, q in ((64, 76, 3), (170, 70, 2.4), (178, 120, 3), (62, 132, 2.4), (92, 62, 2)))
    return cartridge_game("#565e6c", "#1c2350", "#e4483a", stars + '<path d="M120,66 Q152,98 146,150 H94 Q88,98 120,66 Z" fill="#f4f7fb"/><path d="M120,66 Q152,98 146,150 H128 Q138,98 120,66 Z" fill="#cbd5e2"/>'
                          '<circle cx="120" cy="112" r="13" fill="#3a86ff" stroke="#e4483a" stroke-width="5"/><path d="M94,128 L74,164 H96 Z M146,128 L166,164 H144 Z" fill="#e4483a"/>'
                          '<path d="M102,152 H138 L120,206 Z" fill="#ffd23f"/><path d="M110,152 H130 L120,184 Z" fill="#fff3c4"/>')


def cartridge_island():
    return cartridge_game("#6f55b8", "#7fd1ff", "#2f9c68", '<circle cx="164" cy="86" r="17" fill="#ffd23f"/><path d="M58,100 q12,-14 26,-4 q14,-12 24,6 z" fill="#fff"/>'
                          '<polygon points="70,172 112,104 146,172" fill="#7a8494"/><polygon points="100,124 112,104 122,124 112,120" fill="#fff"/><polygon points="116,172 154,128 192,172" fill="#59616f"/>'
                          '<path d="M42,192 q26,-14 52,0 t52,0 t52,0 V226 Q198,232 192,232 H48 Q42,232 42,226 Z" fill="#267f55"/>'
                          '<rect x="80" y="146" width="7" height="32" fill="#5a3a22"/><circle cx="83" cy="142" r="17" fill="#3db576"/>')


BEZELS = {
    "terminal": {"lines": terminal_lines, "frame": terminal_frame, "ruler": terminal_ruler, "bars": terminal_bars, "cat": terminal_cat, "screen": terminal_screen},
    "gazette": {"print": gazette_print, "frame": gazette_frame, "head": lambda: gazette_rule(False), "foot": lambda: gazette_rule(True), "cup": gazette_cup, "quill": gazette_quill},
    "lounge": {"paper": lounge_paper, "frame": lounge_frame, "floor": lounge_floor, "lamp": lounge_lamp, "plant": lounge_plant},
    "cartridge": {"ribs": cartridge_ribs, "frame": cartridge_frame, "vents": cartridge_vents, "slot": cartridge_slot, "rocket": cartridge_rocket, "island": cartridge_island},
}


def bezels(out):
    """THEME-bezel-PART.png: the borders of the four themes above."""
    for theme, parts in BEZELS.items():
        for part, f in parts.items():
            src = os.path.join(out, f"{theme}-bezel-{part}.svg")
            with open(src, "w") as fh:
                fh.write(f())
            subprocess.run(["magick", "-background", "none", "-density", "96", src, "-strip", src[:-3] + "png"], check=True)
            os.remove(src)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    bezels(out)
    if "bezels" in sys.argv[2:]:
        return
    for name, f in (("jingle", jingle), ("kapow", kapow), ("cartridge", cartridge)):
        src = os.path.join(out, f"{name}.svg")
        with open(src, "w") as fh:
            fh.write(f())
        subprocess.run(["magick", "-density", "96", src, "-quality", "90", os.path.join(out, f"{name}.jpg")], check=True)
        os.remove(src)
    for name, f in (("jingle-frame", jingle_frame), ("jingle-tree", jingle_tree), ("jingle-snowman", jingle_snowman),
                    ("jingle-night", jingle_night), ("jingle-lights", jingle_lights), ("jingle-drift", jingle_drift),
                    ("kapow-fade", kapow_fade), ("kapow-city", kapow_city), ("kapow-frame", kapow_frame),
                    ("kapow-burst", kapow_burst), ("kapow-dots", kapow_dots)):
        src = os.path.join(out, f"{name}.svg")
        with open(src, "w") as fh:
            fh.write(f())
        subprocess.run(["magick", "-background", "none", "-density", "96", src, "-strip",
                        os.path.join(out, f"{name}.png")], check=True)
        os.remove(src)
    for name, f in (("kapow-halftone", kapow_halftone), ("kapow-pow", kapow_pow), ("cartridge-shell", cartridge_shell)):
        src = os.path.join(out, f"{name}.svg")
        with open(src, "w") as fh:
            fh.write(f())
        png = os.path.join(out, f"{name}.png")
        subprocess.run(["magick", "-background", "none", "-density", "96", src, "-strip", png], check=True)
        os.remove(src)
    for i, (sys_id, colour) in enumerate(LOUNGE.items()):
        src = os.path.join(out, f"lounge-{sys_id}.svg")
        with open(src, "w") as fh:
            fh.write(lounge(colour, 4000 + i))
        subprocess.run(["magick", "-density", "96", src, "-quality", "80", "-strip", os.path.join(out, f"lounge-{sys_id}.jpg")], check=True)
        os.remove(src)
    for name, f in (("jingle-garland", jingle_garland), ("jingle-bow", jingle_bow), ("jingle-snow", jingle_snow),
                    ("kapow-bubble", kapow_bubble), ("terminal-scan", terminal_scan)):
        src = os.path.join(out, f"{name}.svg")
        with open(src, "w") as fh:
            fh.write(f())
        subprocess.run(["magick", "-background", "none", "-density", "96", src, "-strip", os.path.join(out, f"{name}.png")], check=True)
        os.remove(src)
    font = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../package/nuubos/nuubos-themes/src/themes/kapow/fonts/ComicNeue-Bold.ttf")
    # the same sticker beside the game, larger
    subprocess.run(["magick", os.path.join(out, "kapow-pow.png"), "-font", font, "-pointsize", "92", "-gravity", "center",
                    "-stroke", "#0b0918", "-strokewidth", "14", "-fill", "#0b0918", "-annotate", "-8x-8+6+8", "POW!",
                    "-stroke", "none", "-fill", "#ff4d6d", "-annotate", "-8x-8+0+0", "POW!",
                    "-strip", os.path.join(out, "kapow-bang.png")], check=True)
    png = os.path.join(out, "kapow-pow.png")
    subprocess.run(["magick", png, "-font", font, "-pointsize", "92", "-gravity", "center",
                    "-stroke", "#0b0918", "-strokewidth", "14", "-fill", "#0b0918", "-annotate", "-8x-8+6+8", "POW!",
                    "-stroke", "none", "-fill", "#ff4d6d", "-annotate", "-8x-8+0+0", "POW!",
                    "-resize", "200x200", "-strip", png], check=True)


if __name__ == "__main__":
    main()

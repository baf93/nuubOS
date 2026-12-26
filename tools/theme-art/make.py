#!/usr/bin/env python3
"""Backgrounds and bezel parts of the built-in seasonal and comic themes.

Drawn from code (no outside artwork) as SVG and rasterised by ImageMagick:
    python3 tools/theme-art/make.py OUT_DIR
writes jingle.jpg and kapow.jpg (1920x1080; the theme compiler crops and
scales them per screen class around the theme's focus point) and the
in-game bezel parts (RetroArch patch 0019): jingle-frame.png and
kapow-frame.png (9-slice frames, borders of 14 px), jingle-tree.png and
kapow-burst.png (decorations of the side panels), kapow-dots.png (the
tiled matte), and the comic game cards' parts: kapow-halftone.png (a
transparent dot tile over covers) and kapow-pow.png (the focused card's
sticker, its word set in the theme's own Comic Neue); for Cartridge:
cartridge.jpg (dark ribbed console plastic) and cartridge-shell.png
(a generic cartridge shell, the cover goes on its label: game_card.window
11/12/78/78 % on a card of aspect 0.75); for Jingle's Home: jingle-garland.png, jingle-bow.png (the
focused card's sticker), jingle-snow.png (a flake tile over covers); for
Kapow's Home: kapow-bubble.png (a speech balloon); for Lounge:
lounge-<system>.jpg (one picture per system in its registry colour); for
Terminal: terminal-scan.png (scanlines over covers).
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


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    for name, f in (("jingle", jingle), ("kapow", kapow), ("cartridge", cartridge)):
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
    png = os.path.join(out, "kapow-pow.png")
    subprocess.run(["magick", png, "-font", font, "-pointsize", "92", "-gravity", "center",
                    "-stroke", "#0b0918", "-strokewidth", "14", "-fill", "#0b0918", "-annotate", "-8x-8+6+8", "POW!",
                    "-stroke", "none", "-fill", "#ff4d6d", "-annotate", "-8x-8+0+0", "POW!",
                    "-resize", "200x200", "-strip", png], check=True)


if __name__ == "__main__":
    main()

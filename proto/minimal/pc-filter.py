#!/usr/bin/env python3
"""The CPU filters of RetroArch's patch 0020 against the shaders' formulas (crt.glsl, lcd-grid.glsl):
pc-filter.py crt|grid|sharp SHOT.ppm W H [TURNS] : a still pc-core.c picture (PC_STILL=1) of W x H on SHOT."""
import sys, numpy as np
kind, shot, W, H = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]); turns = int(sys.argv[5]) if len(sys.argv) > 5 else 0
d = open(shot, 'rb').read().split(b'\n', 3); sw, sh = map(int, d[1].split()); got = np.frombuffer(d[3], np.uint8).reshape(sh, sw, 3).astype(float)
y, x = np.mgrid[0:H, 0:W]; c = np.stack([x * 255 // W, y * 255 // H, np.full_like(x, 0x60)], 2)
q = (x < 48) & (y < 48); c[q] = np.where(((x + y) & 1)[q][:, None], 255, 0)
F = (x >= W // 2) & (x < W // 2 + 30) & (y >= 60) & (y < 110) & ((x < W // 2 + 8) | (y < 68) | ((y >= 80) & (y < 88) & (x < W // 2 + 22))); c[F] = 255
c[(x == 0) | (y == 0) | (x == W - 1) | (y == H - 1)] = (255, 0, 0)
r5 = c[..., 0] >> 3; g6 = c[..., 1] >> 2; b5 = c[..., 2] >> 3
src = np.stack([r5 << 3 | r5 >> 2, g6 << 2 | g6 >> 4, b5 << 3 | b5 >> 2], 2).astype(float)
got = np.rot90(got, -turns) if turns else got # the game's way up again
rows = np.where(got.max(2).max(1) > 0)[0]; cols = np.where(got.max(2).max(0) > 0)[0]
got = got[rows[0]:rows[-1] + 1, cols[0]:cols[-1] + 1]; oh, ow = got.shape[:2]
ty, tx = (np.arange(oh) + .5) * H / oh, (np.arange(ow) + .5) * W / ow
def area(n, i):
    e = np.floor((np.arange(n) + 1) * i / n + 1e-9); k = np.clip(((np.arange(n) + 1) * i / n - e) / (i / n), 0, 1); e = e.astype(int); return np.clip(e - 1, 0, i - 1), np.clip(e, 0, i - 1), k
if kind == 'crt':
    f = tx - np.floor(tx) - .5; t = np.clip((abs(f) - .2) / .3, 0, 1); m = .5 * t * t * (3 - 2 * t); b = tx.astype(int); n = np.clip(b + np.where(f < 0, -1, 1), 0, W - 1)
    p = src[ty.astype(int)]; p = p[:, b] * (1 - m)[None, :, None] + p[:, n] * m[None, :, None]
    k = (H - 1) // 288 + 1; s = oh * k / H; whole = abs(s - np.floor(s + .5)) < .01; fl = np.mod(ty / k, 1); st = .25 if s >= 1.99 else 0
    dy = ((np.floor(fl * s + 1e-6) + .5) / s - (.5 - .5 / s)) if whole else fl - .5; lum = (p @ [.299, .587, .114]) / 255
    w = .2 + .14 * lum; p = p * (1 - st * (1 - np.exp(-dy[:, None] ** 2 / (2 * w * w))))[..., None] * (1 + .55 * st); p = np.minimum(p, 255)
else:
    a, b, k = area(oh, H); p = src[a] * (1 - k)[:, None, None] + src[b] * k[:, None, None]
    a, b, k = area(ow, W); p = p[:, a] * (1 - k)[None, :, None] + p[:, b] * k[None, :, None]
    if kind == 'grid':
        def line(n, i): z = i / n; f = np.arange(n) * z; e = np.ceil(f - 1e-6); return np.clip((np.minimum(f + z, e) - np.maximum(f, e - z)) / z, 0, 1)
        p = p * (1 - .25 * np.maximum(line(oh, H)[:, None], line(ow, W)[None, :]))[..., None]
e = abs(got - p); print(f'{kind} {W}x{H} on {ow}x{oh}: worst {e.max():.0f}, mean {e.mean():.2f}, over 6: {(e.max(2) > 6).mean() * 100:.2f} %')

"""Puts the planes of shotplanes over each other as the display engine does
(premultiplied alpha). usage: planes2png.py IN OUT.ppm"""
import sys
d = open(sys.argv[1], "rb").read(); i = 0; base = None
while i < len(d):
    e = d.index(b"\n", i); x, y, w, h = map(int, d[i:e].split()); px = d[e + 1:e + 1 + w * h * 4]; i = e + 1 + w * h * 4
    if base is None:
        W, H, base = w, h, bytearray(px); continue
    for r in range(h):
        for c in range(w):
            if not (0 <= x + c < W and 0 <= y + r < H): continue
            s = (r * w + c) * 4; t = ((y + r) * W + x + c) * 4; a = 255 - px[s + 3]
            if a == 255 and not any(px[s:s + 3]): continue
            for k in range(3): base[t + k] = min(255, px[s + k] + base[t + k] * a // 255)
out = bytearray(W * H * 3); out[0::3], out[1::3], out[2::3] = base[2::4], base[1::4], base[0::4]
open(sys.argv[2], "wb").write(b"P6 %d %d 255\n" % (W, H) + out)

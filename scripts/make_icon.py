#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
"""AcidZero icon: silver panel, one knob, orange LED bar. No image library needed."""
import math, pathlib, struct, sys, zlib
W = H = 256
px = bytearray(3 * W * H)
def put(x, y, c):
    if 0 <= x < W and 0 <= y < H: px[3*(y*W+x):3*(y*W+x)+3] = bytes(c)
for y in range(H):
    for x in range(W):
        t = y / H; put(x, y, (int(226-40*t), int(228-40*t), int(230-40*t)))
for y in range(18, 238):  # dark frame
    for x in range(18, 238):
        if x < 24 or x >= 232 or y < 24 or y >= 232: put(x, y, (60, 62, 66))
cx, cy = 128, 112
for k in range(11):  # scale ticks
    a = math.radians(-135 + 27 * k)
    for r in (82, 84, 86, 88):
        put(int(cx + math.sin(a) * r), int(cy - math.cos(a) * r), (42, 43, 45))
for y in range(-70, 71):  # shaded knob
    for x in range(-70, 71):
        d = math.hypot(x, y)
        if d > 70: continue
        lit = max(0, min(1, 0.5 + 0.5 * (-(x * .5 + y * .8)) / 70))
        c = (85, 88, 91) if d > 62 else tuple(int(140 + (230 - 140) * lit) for _ in range(3))
        put(cx + x, cy + y, c)
a = math.radians(-135 + 270 * 0.62)  # pointer
for s in range(0, 60):
    for w in range(-3, 4):
        put(int(cx + math.sin(a) * s + w * math.cos(a)), int(cy - math.cos(a) * s + w * math.sin(a)), (32, 34, 36))
for i in range(8):  # step keys + LED strip
    x0 = 36 + i * 24
    for y in range(190, 218):
        for x in range(x0, x0 + 18): put(x, y, (242, 242, 242) if y < 214 else (164, 166, 168))
    for y in range(180, 185):
        for x in range(x0 + 4, x0 + 14): put(x, y, (255, 46, 30) if i == 2 else (90, 26, 20))
def chunk(k, d): return struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d) & 0xffffffff)
raw = b"".join(b"\0" + px[y*W*3:(y+1)*W*3] for y in range(H))
pathlib.Path(sys.argv[1]).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", W, H, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))

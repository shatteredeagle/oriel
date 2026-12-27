#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Finds the server marker (the amber flag on the progress bar, Theme.serverMarker) in a screenshot.

  flag.py shot.png     prints "x y n" (centre of the amber pixels, their number) and exits 0 when at least 12 pixels match
                       either theme colour (#f2b84b dark, #8f5200 light); exits 1 when there is no flag
"""
import sys
from PIL import Image

COLOURS = [(0xf2, 0xb8, 0x4b), (0x8f, 0x52, 0x00)]


def near(p, c, tol=22):
    return abs(p[0] - c[0]) <= tol and abs(p[1] - c[1]) <= tol and abs(p[2] - c[2]) <= tol


im = Image.open(sys.argv[1]).convert("RGB")
w, h = im.size
px = im.load()
xs, ys = [], []
for y in range(h):
    for x in range(w):
        p = px[x, y]
        if any(near(p, c) for c in COLOURS):
            xs.append(x); ys.append(y)
if len(xs) < 12:
    sys.exit(1)
print(sum(xs) // len(xs), sum(ys) // len(ys), len(xs))

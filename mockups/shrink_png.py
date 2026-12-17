#!/usr/bin/env python3
"""Palette-quantise the rendered PNGs (256 colours, no dithering) so the folder stays small in git.
Real covers are photographs and make full-colour PNGs about 0.5 MB each. Needs Pillow; skipped if missing."""
import pathlib, sys
try:
    from PIL import Image
except ImportError:
    print("Pillow missing, PNGs left full size"); sys.exit(0)
for f in sorted(pathlib.Path(__file__).resolve().parent.glob("*.png")):
    im = Image.open(f).convert("RGB")
    im.quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).save(f, optimize=True)

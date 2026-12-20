#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate packaging/ios/Assets.xcassets from packaging/icons/oriel-1024.png (the desktop icon art).

iOS applies its own rounded mask, so the app icon must be a full-bleed square without alpha: the rounded
tile of the desktop icon is scaled up to fill the canvas and flattened on its own background colour.
Also writes the launch screen assets (UILaunchScreen in Info.plist: a colour set plus a logo image).

    python3 scripts/ios/make-appicon.py            # needs Pillow; the output is committed, so builds do not need it
"""
import json, os, sys
from PIL import Image

root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
src = Image.open(os.path.join(root, "packaging/icons/oriel-1024.png")).convert("RGBA")
cat = os.path.join(root, "packaging/ios/Assets.xcassets")

# Background colour = the tile colour (sampled well inside the tile, away from the art).
bg = src.getpixel((140, 140))[:3]
# The tile spans about x/y 64..960 of the 1024 canvas.
tile = src.crop((64, 64, 960, 960)).resize((1024, 1024), Image.LANCZOS)
flat = Image.new("RGB", (1024, 1024), bg)
flat.paste(tile, mask=tile.split()[3])

def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        json.dump(data, f, indent=2)
        f.write("\n")

info = {"author": "xcode", "version": 1}
write(f"{cat}/Contents.json", {"info": info})

icon = f"{cat}/AppIcon.appiconset"
os.makedirs(icon, exist_ok=True)
flat.save(f"{icon}/icon-1024.png")
write(f"{icon}/Contents.json", {
    "images": [{"filename": "icon-1024.png", "idiom": "universal", "platform": "ios", "size": "1024x1024"}],
    "info": info})

# Launch screen: the headphones on the tile colour.
logo = flat.crop((200, 200, 824, 840)).resize((312, 320), Image.LANCZOS)
ld = f"{cat}/LaunchLogo.imageset"
os.makedirs(ld, exist_ok=True)
logo.save(f"{ld}/launch-logo.png")
write(f"{ld}/Contents.json", {
    "images": [{"filename": "launch-logo.png", "idiom": "universal", "scale": "2x"}], "info": info})

c = {"color-space": "srgb", "components": {"alpha": "1.000", "red": f"{bg[0]/255:.3f}", "green": f"{bg[1]/255:.3f}", "blue": f"{bg[2]/255:.3f}"}}
write(f"{cat}/LaunchBackground.colorset/Contents.json", {
    "colors": [{"color": c, "idiom": "universal"}], "info": info})
print("wrote", cat, "background", "#%02x%02x%02x" % bg)

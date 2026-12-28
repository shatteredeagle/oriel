"""Render the dmg background (design B) and the mock PNGs, and check label contrast.
Usage: python3 mockups/dmg/make.py   (run from the repo root, needs Pillow)
Writes packaging/macos/dmg/background.png and background@2x.png (shipped; build-dmg.sh turns them into a multi-resolution
TIFF with tiffutil) and mockups/dmg/mock-b-{light,dark}.png.
Finder draws the icon labels itself: black text in light mode, white in dark mode. The label band is therefore a flat
mid tone whose relative luminance sits where BOTH black and white text reach WCAG 4.5:1 (L between 0.175 and 0.183)."""
import glob, sys
from PIL import Image, ImageDraw, ImageFont
W, H = 660, 400
APP = (180, 170); APPS = (480, 170)   # icon centres, same as packaging/macos/dmg/settings.py
ICON = 128
LABEL_Y = (APP[1] + ICON // 2 + 4, APP[1] + ICON // 2 + 44)   # rows where Finder draws the labels (points)
LABEL_X = ((APP[0] - 80, APP[0] + 80), (APPS[0] - 80, APPS[0] + 80))
BAND = (LABEL_Y[0] - 8, LABEL_Y[1] + 8)   # flat colour rows
OUT = "packaging/macos/dmg"


def lin(c):
    c /= 255
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def lum(rgb): return 0.2126 * lin(rgb[0]) + 0.7152 * lin(rgb[1]) + 0.0722 * lin(rgb[2])


def contrast(a, b):
    la, lb = sorted((lum(a), lum(b)), reverse=True)
    return (la + 0.05) / (lb + 0.05)


def worst(rgb): return min(contrast(rgb, (0, 0, 0)), contrast(rgb, (255, 255, 255)))


def band_colour():
    """App-blue tinted (hue of #2a69ad) mid tone with the best worst-case contrast against black and white."""
    best = None
    for r in range(60, 140):
        for g in range(r, 170):
            for b in range(g, 200):
                if abs((r / b) - 0.42) > 0.05 or abs((g / b) - 0.62) > 0.05: continue
                w = worst((r, g, b))
                if best is None or w > best[0]: best = (w, (r, g, b))
    return best[1]


BAND_RGB = band_colour()
TOP = (112, 160, 214)       # lighter app blue above the icons
BOTTOM = (22, 44, 78)       # dark navy for the caption


def font(sz):
    for root in ("/usr/share/fonts", "/System/Library/Fonts", "/Library/Fonts"):
        for p in glob.glob(f"{root}/**/*.ttf", recursive=True):
            if any(n in p for n in ("Inter-Regular", "DejaVuSans.ttf", "Roboto-Regular")): return ImageFont.truetype(p, sz)
    try: return ImageFont.load_default(size=sz)   # Pillow >= 10.1: scalable default that honours the size
    except TypeError: return ImageFont.load_default()


def lerp(a, b, t): return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def row_colour(y):
    if y < BAND[0]: return lerp(TOP, BAND_RGB, y / BAND[0])
    if y <= BAND[1]: return BAND_RGB
    return lerp(BAND_RGB, BOTTOM, (y - BAND[1]) / (H - BAND[1]))


def bg(s):
    im = Image.new("RGB", (W * s, H * s)); d = ImageDraw.Draw(im)
    for y in range(H * s): d.line([(0, y), (W * s, y)], fill=row_colour(y / s))
    y = APP[1] * s; x0 = (APP[0] + ICON // 2 + 28) * s; x1 = (APPS[0] - ICON // 2 - 28) * s
    d.line([(x0, y), (x1, y)], fill=(255, 255, 255), width=3 * s)
    d.line([(x1 - 12 * s, y - 11 * s), (x1, y), (x1 - 12 * s, y + 11 * s)], fill=(255, 255, 255), width=3 * s, joint="curve")
    f = font(15 * s); t = "Drag Oriel to Applications"
    d.text(((W * s - d.textlength(t, font=f)) / 2, 318 * s), t, font=f, fill=(255, 255, 255))
    return im


def mock(dark):
    s = 2; im = bg(s); d = ImageDraw.Draw(im)
    icon = Image.open("packaging/icons/oriel-1024.png").convert("RGBA").resize((ICON * s, ICON * s), Image.LANCZOS)
    im.paste(icon, ((APP[0] - ICON // 2) * s, (APP[1] - ICON // 2) * s), icon)
    cx, cy = APPS[0] * s, APPS[1] * s; r = ICON * s // 2   # stand-in for Finder's Applications icon
    d.rounded_rectangle([cx - r + 8 * s, cy - r * .62, cx - r * .1, cy - r * .3], radius=6 * s, fill=(60, 120, 190))
    d.rounded_rectangle([cx - r + 8 * s, cy - r * .5, cx + r - 8 * s, cy + r * .72], radius=10 * s, fill=(92, 160, 226))
    f = font(13 * s); col = (255, 255, 255) if dark else (0, 0, 0)
    for name, (x, y) in (("Oriel", APP), ("Applications", APPS)):
        d.text((x * s - d.textlength(name, font=f) / 2, (y + ICON // 2 + 10) * s), name, font=f, fill=col)
    out = Image.new("RGB", (W * s, (H + 28) * s), (40, 40, 42) if dark else (236, 236, 236)); out.paste(im, (0, 28 * s))
    ImageDraw.Draw(out).text((W * s / 2 - 40 * s, 6 * s), "Oriel 0.2.2", font=font(13 * s), fill=(220, 220, 220) if dark else (60, 60, 60))
    return out


if __name__ == "__main__":
    one = bg(1)
    one.save(f"{OUT}/background.png"); bg(2).save(f"{OUT}/background@2x.png")
    mock(False).save("mockups/dmg/mock-b-light.png"); mock(True).save("mockups/dmg/mock-b-dark.png")
    # contrast: every pixel under the label rectangles vs black (light mode) and white (dark mode)
    lo_b = lo_w = 99
    for (xa, xb) in LABEL_X:
        for x in range(xa, xb):
            for y in range(LABEL_Y[0], LABEL_Y[1]):
                p = one.getpixel((x, y)); lo_b = min(lo_b, contrast(p, (0, 0, 0))); lo_w = min(lo_w, contrast(p, (255, 255, 255)))
    cap = contrast(one.getpixel((330, 322)), (255, 255, 255))
    print(f"band colour {BAND_RGB}  labels: black text {lo_b:.2f}:1, white text {lo_w:.2f}:1  (caption background vs white {cap:.2f}:1)")
    if min(lo_b, lo_w) < 4.5: sys.exit("label contrast below 4.5:1")

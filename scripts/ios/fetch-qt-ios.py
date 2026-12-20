#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Install Qt for iOS (6.12.x) without the online installer or aqtinstall.

aqtinstall 3.3 only knows the old single "ios" arch; since Qt 6.12 the simulator and the device
kit are separate repositories (qt6_6121_simulator_arm64, qt6_6121_device). This downloads the
.7z archives straight from download.qt.io and unpacks them with bsdtar (macOS tar reads 7z).

    python3 scripts/ios/fetch-qt-ios.py [--version 6.12.1] [--kit simulator_arm64|device] [--dest ~/Qt]

Result: <dest>/_ex/<kit>/<version>/ios (the kit root, pass it as CMAKE_PREFIX_PATH / use its bin/qt-cmake).
Host tools come from the macOS desktop kit of the same version (aqt install-qt mac desktop 6.12.1 clang_64):
see docs/ios/build-ios.md.
"""
import argparse, os, subprocess, sys, xml.etree.ElementTree as ET

ap = argparse.ArgumentParser()
ap.add_argument("--version", default="6.12.1")
ap.add_argument("--kit", default="simulator_arm64", choices=["simulator_arm64", "simulator_x86_64", "device"])
ap.add_argument("--dest", default=os.path.expanduser("~/Qt"))
ap.add_argument("--addons", nargs="*", default=["qtmultimedia", "qtspeech", "qtwebsockets", "qtshadertools", "qtimageformats"])
a = ap.parse_args()

v = a.version.replace(".", "")
base = f"https://download.qt.io/online/qtsdkrepository/mac_x64/ios/qt6_{v}/qt6_{v}_{a.kit}"
sfx = "ios" if a.kit == "device" else "ios_" + a.kit
want = [f"qt.qt6.{v}.qtforios", f"qt.qt6.{v}.qtforios." + a.kit]
want += [f"qt.qt6.{v}.addons.{m}.{sfx}" for m in a.addons]

dl = os.path.join(a.dest, "_dl", a.kit)
ex = os.path.join(a.dest, "_ex", a.kit)
os.makedirs(dl, exist_ok=True)
os.makedirs(ex, exist_ok=True)
root = ET.fromstring(subprocess.check_output(["curl", "-sfL", base + "/Updates.xml"]))
seen = set()
for pu in root.iter("PackageUpdate"):
    name = pu.findtext("Name")
    if name not in want:
        continue
    ver = pu.findtext("Version")
    for arc in [x.strip() for x in (pu.findtext("DownloadableArchives") or "").split(",") if x.strip()]:
        p = os.path.join(dl, f"{name}_{ver}{arc}")
        if not os.path.exists(p):
            subprocess.check_call(["curl", "-sfL", "-o", p, f"{base}/{name}/{ver}{arc}"])
        subprocess.check_call(["tar", "-xf", p, "-C", ex])
        print("ok", name, arc, flush=True)
        seen.add(name)
missing = [w for w in want if w not in seen]
if missing:
    print("not found in the repository:", ", ".join(missing), file=sys.stderr)
print("extracted to", ex)

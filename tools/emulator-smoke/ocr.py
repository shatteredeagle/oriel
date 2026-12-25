#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""OCR helper for the smoke test (needs the `tesseract` binary).

  ocr.py text  shot.png                 print the recognised text (lower-cased words, one per line group)
  ocr.py has   shot.png word [word...]  exit 0 when every word occurs (case-insensitive substring)
  ocr.py findlast shot.png word         like find, but the LAST token that equals `word` exactly
  ocr.py find  shot.png word            print "x y" of the centre of the first word that contains `word`; exit 1 if absent
"""
import csv, io, os, subprocess, sys, urllib.request

CACHE = os.path.expanduser(os.environ.get("ORIEL_EMU_CACHE", "~/.cache/oriel-emu")) + "/tessdata"


def tess_env():
    """Many distros ship tesseract without the English data; fetch the small one into the cache once."""
    env = dict(os.environ)
    langs = subprocess.run(["tesseract", "--list-langs"], capture_output=True, text=True, env=env).stdout.split()
    if "eng" not in langs:
        f = CACHE + "/eng.traineddata"
        if not os.path.exists(f):
            os.makedirs(CACHE, exist_ok=True)
            urllib.request.urlretrieve("https://github.com/tesseract-ocr/tessdata_fast/raw/main/eng.traineddata", f)
        env["TESSDATA_PREFIX"] = CACHE
    return env


def words(png):
    out = subprocess.run(["tesseract", png, "-", "--psm", "11", "-c", "tessedit_create_tsv=1"], capture_output=True, text=True, check=True, env=tess_env()).stdout
    rows = []
    for r in csv.DictReader(io.StringIO(out), delimiter="\t", quoting=csv.QUOTE_NONE):
        t = (r.get("text") or "").strip()
        if t and float(r.get("conf") or -1) >= 0:
            rows.append((t, int(r["left"]) + int(r["width"]) // 2, int(r["top"]) + int(r["height"]) // 2))
    return rows


def main():
    cmd, png, rest = sys.argv[1], sys.argv[2], sys.argv[3:]
    w = words(png)
    if cmd == "text":
        print(" ".join(t for t, _, _ in w))
    elif cmd == "has":
        blob = " ".join(t for t, _, _ in w).lower()
        sys.exit(0 if all(x.lower() in blob for x in rest) else 1)
    elif cmd == "findlast":
        hits = [(x, y) for t, x, y in w if t.lower().strip(".,:") == rest[0].lower()]
        if not hits:
            sys.exit(1)
        print(*hits[-1])
    elif cmd == "find":
        for t, x, y in w:
            if rest[0].lower() in t.lower():
                print(x, y)
                return
        sys.exit(1)


main()

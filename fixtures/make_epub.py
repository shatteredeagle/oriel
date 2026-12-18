#!/usr/bin/env python3
"""Generates fixtures/tiny.epub and fixtures/tiny-wordmap.json (original text, no copyrighted material).

The word map mimics BookBridge: points [seconds, chapter_index, "/4/..:offset"], one per word, in document
order, where chapter_index indexes `chapters` and the path is element/text steps from <html> (even = element,
odd = text node, ":n" = character offset in the raw text node). Run: python3 fixtures/make_epub.py
"""
import json, struct, zlib, zipfile, os, re
from xml.sax.saxutils import escape

here = os.path.dirname(os.path.abspath(__file__))

def png(w, h, rgb):
    raw = b"".join(b"\x00" + bytes(rgb) * w for _ in range(h))
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")

CH1 = [
    ("h1", "One"),
    ("p", 'Mr. Alder opened the door. "Is anyone here?" he asked. Nobody answered.'),
    ("p", '"Hello," said Dr. Wren, stepping out of the dark. "You are late." She smiled at him...and then she frowned.'),
    ("p", 'He said, "I walked from St. Mary’s Road. It took 2.5 hours!" The <em>clock</em> struck nine. J. R. Pell laughed; it was a short laugh.'),
    ("p", "The lamp flickered&nbsp;twice. Wait—was that a footstep? He listened, and the house was silent."),
    ("p", '<img src="../images/dot.png" alt="a dot"/>'),
]
CH2 = [
    ("h1", "Two"),
    ("p", "Morning came slowly. The fog sat on the river like a lid, and the boats waited."),
    ("p", '"Why?" she asked. "Because it is raining," he said. "Is that all?" "That is all."'),
    ("p", "A last line, with <b>bold</b> text, and an ending that stops here."),
]

def xhtml(title, items):
    body = "".join("<%s>%s</%s>\n" % (t, x, t) for t, x in items)
    return ('<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE html PUBLIC "-//W3C//DTD XHTML 1.1//EN" "http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd">\n'
            '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>%s</title><link rel="stylesheet" href="style.css" type="text/css"/></head>\n<body>\n%s</body></html>\n' % (title, body))

CSS = "p { text-indent: 1em; margin: 0 } h1 { text-align: center } em { font-style: italic } .c { text-align: center }"
OPF = """<?xml version="1.0" encoding="utf-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">urn:uuid:00000000-0000-4000-8000-000000000001</dc:identifier>
<dc:title>The Tiny Test Book</dc:title><dc:creator>A. Fixture</dc:creator><dc:language>en</dc:language></metadata>
<manifest>
<item id="nav" href="text/nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>
<item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>
<item id="c1" href="text/ch1.xhtml" media-type="application/xhtml+xml"/>
<item id="c2" href="text/ch2.xhtml" media-type="application/xhtml+xml"/>
<item id="css" href="text/style.css" media-type="text/css"/>
<item id="dot" href="images/dot.png" media-type="image/png"/>
</manifest>
<spine toc="ncx"><itemref idref="nav" linear="no"/><itemref idref="c1"/><itemref idref="c2"/></spine>
</package>
"""
NAV = """<?xml version="1.0" encoding="utf-8"?>
<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head><title>Contents</title></head><body>
<nav epub:type="toc"><ol><li><a href="ch1.xhtml">One</a></li><li><a href="ch2.xhtml">Two</a><ol><li><a href="ch2.xhtml#late">Late in Two</a></li></ol></li></ol></nav></body></html>
"""
NCX = """<?xml version="1.0" encoding="utf-8"?>
<ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1"><navMap>
<navPoint id="n1" playOrder="1"><navLabel><text>One</text></navLabel><content src="text/ch1.xhtml"/></navPoint>
<navPoint id="n2" playOrder="2"><navLabel><text>Two</text></navLabel><content src="text/ch2.xhtml"/></navPoint>
</navMap></ncx>
"""
CONTAINER = '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>'

files = {
    "OEBPS/content.opf": OPF, "OEBPS/text/nav.xhtml": NAV, "OEBPS/toc.ncx": NCX,
    "OEBPS/text/ch1.xhtml": xhtml("One", CH1), "OEBPS/text/ch2.xhtml": xhtml("Two", CH2).replace("<b>bold</b> text,", '<b>bold</b> text, <span id="late">and</span>'),
    "OEBPS/text/style.css": CSS, "OEBPS/images/dot.png": png(40, 40, (200, 80, 40)),
}
epub = os.path.join(here, "tiny.epub")
with zipfile.ZipFile(epub, "w") as z:
    z.writestr(zipfile.ZipInfo("mimetype", (2020, 1, 1, 0, 0, 0)), "application/epub+zip", zipfile.ZIP_STORED)
    z.writestr(zipfile.ZipInfo("META-INF/container.xml", (2020, 1, 1, 0, 0, 0)), CONTAINER, zipfile.ZIP_DEFLATED)
    for n, d in files.items():
        zi = zipfile.ZipInfo(n, (2020, 1, 1, 0, 0, 0)); zi.compress_type = zipfile.ZIP_DEFLATED
        z.writestr(zi, d)

# word map: walk the real DOM in document order
from lxml import etree
points, t = [], 1.0
chapters = []
for idx, name in enumerate(["OEBPS/text/ch1.xhtml", "OEBPS/text/ch2.xhtml"]):
    chapters.append({"href": name, "spine_index": idx + 1, "spine_step": 2 * (idx + 2)})
    src = files[name].replace("&nbsp;", "&#160;")
    src = re.sub(r"<\?xml[^>]*\?>\n", "", src); src = re.sub(r"<!DOCTYPE[^>]*>\n", "", src)
    root = etree.fromstring(src.encode("utf-8"))
    def emit(text, path):
        global t
        for m in re.finditer(r"\S+", text or ""):
            points.append([round(t, 3), idx, "%s:%d" % (path, m.start())]); t += 0.35
    def walk(el, path):
        kids = [c for c in el if isinstance(c.tag, str)]
        emit(el.text, path + "/1")
        for k, c in enumerate(kids):
            walk(c, "%s/%d" % (path, 2 * (k + 1)))
            emit(c.tail, "%s/%d" % (path, 2 * k + 3))
    walk(root[1], "/4")
    t += 2.0
json.dump({"abs_id": "fixture-book", "align_method": "fixture", "chapters": chapters, "duration": round(t, 3), "epub": {"filename": "tiny.epub"},
           "format": 1, "map_version": "fixture-1", "points": points, "quality_score": 1.0, "status": "ready"},
          open(os.path.join(here, "tiny-wordmap.json"), "w"), separators=(",", ":"))
print(len(points), "points,", round(t, 1), "s")

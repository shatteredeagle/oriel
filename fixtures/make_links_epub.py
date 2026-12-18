#!/usr/bin/env python3
"""Generates fixtures/links.epub: a small book with original text for the reader's search, link, footnote, selection,
bookmark and highlight tests. Run: python3 fixtures/make_links_epub.py"""
import os, zipfile

here = os.path.dirname(os.path.abspath(__file__))
HEAD = ('<?xml version="1.0" encoding="utf-8"?>\n<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops">'
        '<head><title>%s</title></head>\n<body>\n%s</body></html>\n')

FILLER = ["The harbour was quiet and the tide had gone out, leaving the boats leaning on the mud like tired cattle.",
          "Nobody in the village could say who had first hung the lantern at the end of the pier, only that it had always been lit.",
          "Wren walked slowly along the wall, counting the stones, and every stone she counted seemed to have a different name.",
          "In the evenings the old men argued about the weather, and the weather, as if to spite them, did the opposite."]

def paras(n, extra=None, start=0):
    out = []
    for i in range(n):
        out.append("<p>%s</p>\n" % FILLER[(i + start) % len(FILLER)])
        if extra and i in extra: out.append("<p>%s</p>\n" % extra[i])
    return "".join(out)

ch1 = HEAD % ("Alpha", "<h1>Alpha</h1>\n" + paras(3) +
    '<p id="intro">The Lantern was lit again. See <a href="ch2.xhtml#target">the second chapter</a> for the rest, '
    '<a href="ch2.xhtml">its first page</a>, or jump to <a href="#heading-later">the later part</a>.<sup><a epub:type="noteref" href="notes.xhtml#fn1">1</a></sup> Read more on '
    '<a href="https://example.com/lanterns?x=1">the lantern society</a>.</p>\n' + paras(6, start=1) +
    '<h2 id="heading-later">Later</h2>\n<p id="later">This is the later part, where the lantern burns low.</p>\n' + paras(4, start=2))
ch2 = HEAD % ("Beta", "<h1>Beta</h1>\n" + paras(5) +
    '<h2 id="target">The Target</h2>\n<p>Here is the target paragraph, and the Lantern appears once more.</p>\n' + paras(8, start=3) +
    '<p>Last words: the lantern was never lit again.</p>\n')
notes = HEAD % ("Notes", '<aside id="fn1" epub:type="footnote"><p>1. A short note: the lantern society met on Tuesdays.</p></aside>\n')
nav = HEAD % ("Contents", '<nav epub:type="toc"><ol><li><a href="ch1.xhtml">Alpha</a></li><li><a href="ch2.xhtml">Beta</a></li></ol></nav>')
opf = """<?xml version="1.0" encoding="utf-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">urn:uuid:00000000-0000-4000-8000-000000000002</dc:identifier>
<dc:title>The Linked Test Book</dc:title><dc:creator>A. Fixture</dc:creator><dc:language>en</dc:language></metadata>
<manifest>
<item id="nav" href="text/nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>
<item id="c1" href="text/ch1.xhtml" media-type="application/xhtml+xml"/>
<item id="c2" href="text/ch2.xhtml" media-type="application/xhtml+xml"/>
<item id="n" href="text/notes.xhtml" media-type="application/xhtml+xml"/>
</manifest>
<spine><itemref idref="nav" linear="no"/><itemref idref="c1"/><itemref idref="c2"/><itemref idref="n"/></spine>
</package>
"""
container = '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>'
files = {"OEBPS/content.opf": opf, "OEBPS/text/nav.xhtml": nav, "OEBPS/text/ch1.xhtml": ch1, "OEBPS/text/ch2.xhtml": ch2, "OEBPS/text/notes.xhtml": notes}
with zipfile.ZipFile(os.path.join(here, "links.epub"), "w") as z:
    z.writestr(zipfile.ZipInfo("mimetype", (2020, 1, 1, 0, 0, 0)), "application/epub+zip", zipfile.ZIP_STORED)
    zi = zipfile.ZipInfo("META-INF/container.xml", (2020, 1, 1, 0, 0, 0)); zi.compress_type = zipfile.ZIP_DEFLATED; z.writestr(zi, container)
    for n, d in files.items():
        zi = zipfile.ZipInfo(n, (2020, 1, 1, 0, 0, 0)); zi.compress_type = zipfile.ZIP_DEFLATED; z.writestr(zi, d)
print("links.epub written")

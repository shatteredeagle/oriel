#!/usr/bin/env python3
"""Generate the synthetic demo library used by the fixtures, the QML mock layer and the mockups.

Run from anywhere:  python3 mockups/gen_mock_data.py

Everything here is invented or public domain: public-domain titles and authors,
made-up narrators, ids derived from uuid5 over a fixed example namespace, paths
under /audiobooks/<Author>/<Title>, and procedurally drawn cover tiles (flat
colour plus title typography, no artwork). Writes, deterministically:

  fixtures/library-items.json   full /api/libraries/{id}/items?minified=0 reply
  fixtures/me.json, fixtures/login-ok.json   progress entries patched to point at fixture books
  qml/mock/MockData.js          rows for the QML mock layer
  mockups/covers/<id>.jpg       a cover tile for about half of the books
"""
import json, pathlib, re, uuid, zlib

root = pathlib.Path(__file__).resolve().parent.parent
NS = uuid.UUID("00000000-0000-4000-8000-00000000abcd")      # example namespace, not a real server
LIB_ID = str(uuid.uuid5(NS, "library:audiobooks"))
FOLDER_ID = str(uuid.uuid5(NS, "folder:audiobooks"))

def rid(*parts): return str(uuid.uuid5(NS, ":".join(parts)))

AUSTEN, VERNE, DOYLE, BAUM = "Jane Austen", "Jules Verne", "Arthur Conan Doyle", "L. Frank Baum"
WELLS, TWAIN, DICKENS, MELVILLE = "H. G. Wells", "Mark Twain", "Charles Dickens", "Herman Melville"
STOKER, SHELLEY, CARROLL, STEVENSON = "Bram Stoker", "Mary Shelley", "Lewis Carroll", "Robert Louis Stevenson"
LONDON, WILDE, GRIMM = "Jack London", "Oscar Wilde", "Jacob Grimm, Wilhelm Grimm"

NARRATORS = ["Eleanor Whitfield", "Marcus Hale", "Priya Raman", "Tom Ashby", "Clara Voss",
             "Julian Reeve", "Nora Bell", "Samuel Okoro", "Hannah Lindqvist", "Oliver Penn"]

# title, author, series, hours, year, tracks (audio files), chapters
B = []
def add(title, author, series, hours, year, tracks=1, chapters=None):
    B.append(dict(title=title, author=author, series=series, hours=hours, year=year, tracks=tracks,
                  chapters=chapters or max(8, int(hours * 2))))

for t, h, y, tr in [("Pride and Prejudice", 11.6, 1813, 1), ("Emma", 16.1, 1815, 1), ("Sense and Sensibility", 12.3, 1811, 1),
                    ("Persuasion", 8.1, 1817, 1), ("Northanger Abbey", 8.0, 1817, 1), ("Mansfield Park", 17.0, 1814, 3)]:
    add(t, AUSTEN, "", h, y, tr)
for t, h, y in [("Twenty Thousand Leagues Under the Sea", 13.6, 1870), ("Around the World in Eighty Days", 8.2, 1872),
                ("Journey to the Center of the Earth", 7.9, 1864), ("From the Earth to the Moon", 5.6, 1865),
                ("The Mysterious Island", 19.3, 1875), ("Michael Strogoff", 14.4, 1876), ("Five Weeks in a Balloon", 7.1, 1863)]:
    add(t, VERNE, "", h, y)
for i, (t, h, y) in enumerate([("A Study in Scarlet", 4.5, 1887), ("The Sign of the Four", 4.3, 1890),
                               ("The Adventures of Sherlock Holmes", 11.2, 1892), ("The Memoirs of Sherlock Holmes", 8.6, 1893),
                               ("The Hound of the Baskervilles", 6.5, 1902), ("The Return of Sherlock Holmes", 13.0, 1905),
                               ("The Valley of Fear", 5.9, 1915), ("His Last Bow", 7.2, 1917),
                               ("The Case-Book of Sherlock Holmes", 9.1, 1927)], 1):
    add(t, DOYLE, "Sherlock Holmes #%d" % i, h, y, 2 if i == 3 else 1)
add("The Lost World", DOYLE, "", 7.4, 1912)
add("The White Company", DOYLE, "", 15.2, 1891)
for i, (t, h, y) in enumerate([("The Wonderful Wizard of Oz", 3.9, 1900), ("The Marvelous Land of Oz", 5.4, 1904),
                               ("Ozma of Oz", 4.7, 1907), ("Dorothy and the Wizard in Oz", 4.8, 1908),
                               ("The Road to Oz", 4.2, 1909), ("The Emerald City of Oz", 6.3, 1910),
                               ("The Patchwork Girl of Oz", 6.6, 1913), ("Tik-Tok of Oz", 6.1, 1914),
                               ("The Scarecrow of Oz", 5.7, 1915), ("Rinkitink in Oz", 5.5, 1916),
                               ("The Lost Princess of Oz", 6.0, 1917), ("The Tin Woodman of Oz", 5.8, 1918),
                               ("The Magic of Oz", 5.1, 1919), ("Glinda of Oz", 4.6, 1920)], 1):
    add(t, BAUM, "Oz #%d" % i, h, y)
for t, h, y in [("The Time Machine", 3.4, 1895), ("The War of the Worlds", 6.2, 1898),
                ("The Invisible Man", 5.4, 1897), ("The Island of Doctor Moreau", 4.9, 1896)]:
    add(t, WELLS, "", h, y)
add("The Adventures of Tom Sawyer", TWAIN, "", 7.7, 1876)
add("Adventures of Huckleberry Finn", TWAIN, "", 11.4, 1884, 2)
add("The Prince and the Pauper", TWAIN, "", 9.0, 1881)
for t, h, y in [("A Christmas Carol", 3.0, 1843), ("Great Expectations", 18.6, 1861),
                ("Oliver Twist", 18.7, 1838), ("A Tale of Two Cities", 13.5, 1859)]:
    add(t, DICKENS, "", h, y)
add("Moby Dick", MELVILLE, "", 24.8, 1851, 3, 135)
add("Dracula", STOKER, "", 15.9, 1897, 2)
add("Frankenstein", SHELLEY, "", 8.6, 1818)
add("Alice's Adventures in Wonderland", CARROLL, "Alice #1", 2.8, 1865)
add("Through the Looking-Glass", CARROLL, "Alice #2", 3.1, 1871)
add("Treasure Island", STEVENSON, "", 8.0, 1883)
add("Strange Case of Dr Jekyll and Mr Hyde", STEVENSON, "", 2.7, 1886)
add("Kidnapped", STEVENSON, "", 9.6, 1886)
add("The Call of the Wild", LONDON, "", 3.0, 1903)
add("White Fang", LONDON, "", 7.4, 1906)
add("The Picture of Dorian Gray", WILDE, "", 8.4, 1890)
add("Grimm's Fairy Tales", GRIMM, "", 14.3, 1812, 4)
add("Jane Eyre", "Charlotte Bronte", "", 19.0, 1847, 2)
add("Wuthering Heights", "Emily Bronte", "", 12.0, 1847)
add("The Count of Monte Cristo", "Alexandre Dumas", "", 52.5, 1844, 6, 117)
add("The Three Musketeers", "Alexandre Dumas", "", 24.6, 1844, 2)
add("Three Men in a Boat", "Jerome K. Jerome", "", 6.4, 1889)
add("The Wind in the Willows", "Kenneth Grahame", "", 7.0, 1908)

for b in B:
    b["narrator"] = NARRATORS[zlib.crc32(b["author"].encode()) % len(NARRATORS)]
    # a few titles carry the "(Unabridged)" suffix common in real catalogues
    if zlib.crc32(b["title"].encode()) % 6 == 0:
        b["title"] += " (Unabridged)"
    b["id"] = rid("item", b["title"])
    b["duration"] = round(b["hours"] * 3600 + (zlib.crc32(b["id"].encode()) % 1000) / 10, 3)
    b["addedAt"] = 1760000000 + (zlib.crc32(b["id"].encode()) % 90) * 86400 + zlib.crc32(b["title"].encode()) % 86400

def sortkey(b): return re.sub(r"^(the|a|an)\s+", "", b["title"].lower())
B.sort(key=sortkey)

for i, b in enumerate(B):
    b["progress"], b["isFinished"] = 0.0, False
    if i % 7 == 0:
        b["progress"] = round(0.08 + (zlib.crc32(b["id"].encode()) >> 8) % 85 / 100, 2)
    elif i % 11 == 3:
        b["progress"], b["isFinished"] = 1.0, True
    b["hasCover"] = i % 2 == 0

DESC = "A public-domain classic, recorded here with an invented narrator for demonstration."

def item(b):
    pdir = "/audiobooks/%s/%s" % (b["author"].split(",")[0], b["title"].replace(" (Unabridged)", ""))
    size = int(b["duration"] * 8000)
    t = b["addedAt"] * 1000
    return {
        "id": b["id"], "ino": str(10**15 + zlib.crc32(b["id"].encode())), "oldLibraryItemId": None,
        "libraryId": LIB_ID, "folderId": FOLDER_ID, "path": pdir, "relPath": pdir[len("/audiobooks/"):],
        "isFile": False, "mtimeMs": t - 86400000, "ctimeMs": t - 3000, "birthtimeMs": 0,
        "addedAt": t, "updatedAt": t, "isMissing": False, "isInvalid": False, "mediaType": "book",
        "media": dict({
            "id": rid("media", b["id"]),
            "metadata": {
                "title": b["title"], "titleIgnorePrefix": b["title"], "subtitle": None,
                "authorName": b["author"],
                "authorNameLF": ", ".join(" ".join(reversed(a.strip().rsplit(" ", 1))).replace(" ", ", ", 1) if " " in a.strip() else a for a in b["author"].split(",")) if "," not in b["author"] else b["author"],
                "narratorName": b["narrator"], "seriesName": b["series"],
                "genres": ["Classics"], "publishedYear": str(b["year"]), "publishedDate": None,
                "publisher": "Example Audio", "description": DESC, "isbn": None, "asin": None,
                "language": "English", "explicit": False, "abridged": False,
            },
            "coverPath": pdir + "/cover.jpg", "tags": [],
            "numTracks": b["tracks"], "numAudioFiles": b["tracks"], "numChapters": b["chapters"],
            "duration": b["duration"], "size": size,
        }, **({"ebookFormat": "epub"} if b["title"].startswith(("Pride", "Dracula", "Emma")) else {})),
        "numFiles": b["tracks"] + 2, "size": size + 400000,
    }

# ---- fixtures
fx = root / "fixtures"
items = [item(b) for b in B]
(fx / "library-items.json").write_text(json.dumps(
    {"results": items, "total": len(items), "limit": 500, "page": 0, "sortDesc": False, "mediaType": "book",
     "minified": False, "collapseseries": False, "include": "", "offset": 0}, indent=1) + "\n")

by = {b["title"]: b for b in B}
def find(prefix): return next(b for b in B if b["title"].startswith(prefix))
prog, fin = find("Moby Dick"), find("Dracula")
def patch_progress(lst):
    lst[0].update(libraryItemId=prog["id"], duration=prog["duration"], currentTime=prog["duration"] * 0.25)
    lst[1].update(libraryItemId=fin["id"], duration=fin["duration"], currentTime=fin["duration"])
for name, getter in [("me.json", lambda d: d["mediaProgress"]), ("login-ok.json", lambda d: d["user"]["mediaProgress"])]:
    p = fx / name
    d = json.loads(p.read_text())
    patch_progress(getter(d))
    if "userDefaultLibraryId" in d: d["userDefaultLibraryId"] = LIB_ID
    p.write_text(json.dumps(d, indent=2) + "\n")
for name in ["libraries.json", "item-expanded.json", "item-expanded-legacy.json", "play-session.json"]:
    p = fx / name
    s = p.read_text()
    s = re.sub(r"[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}", lambda m: LIB_ID if m.group(0) not in (FOLDER_ID,) else m.group(0), s)
    p.write_text(s)
lj = json.loads((fx / "libraries.json").read_text())
lj["libraries"][0]["folders"][0].update(id=FOLDER_ID, libraryId=LIB_ID)
(fx / "libraries.json").write_text(json.dumps(lj, indent=2) + "\n")

# ---- QML mock data
rows = [{"bookId": b["id"], "title": b["title"], "author": b["author"], "narrator": b["narrator"],
         "series": b["series"], "durationSec": round(b["duration"], 1), "addedAt": b["addedAt"],
         "hasCover": b["hasCover"], "progress": b["progress"], "isFinished": b["isFinished"]} for b in B]
(root / "qml/mock/MockData.js").write_text("\n".join([
    "// GENERATED by mockups/gen_mock_data.py (synthetic public-domain library). Do not edit.",
    ".pragma library", "var books = " + json.dumps(rows, indent=1, ensure_ascii=False) + ";", ""]))

# ---- procedural covers
from PIL import Image, ImageDraw, ImageFont
cdir = root / "mockups/covers"
cdir.mkdir(exist_ok=True)
for old in cdir.glob("*.jpg"): old.unlink()
PALETTE = ["#7b3f3f", "#3f5f7b", "#4a6b4a", "#6b4a7b", "#8a6a2f", "#2f6b6b", "#7b4a5f", "#4f4f7b", "#6b5a3f", "#3f6b55"]
def font(size, bold=True):
    for n in ("DejaVuSerif-Bold.ttf", "DejaVuSans-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSerif-Bold.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf"):
        try: return ImageFont.truetype(n, size)
        except OSError: pass
    return ImageFont.load_default(size)
def wrap(d, text, f, width):
    lines, cur = [], ""
    for w in text.split():
        t = (cur + " " + w).strip()
        if d.textlength(t, font=f) <= width or not cur: cur = t
        else: lines.append(cur); cur = w
    return lines + [cur]
W, H = 360, 360
for b in B:
    if not b["hasCover"]: continue
    im = Image.new("RGB", (W, H), PALETTE[zlib.crc32(b["id"].encode()) % len(PALETTE)])
    d = ImageDraw.Draw(im)
    d.rectangle([10, 10, W - 11, H - 11], outline=(255, 255, 255, 90), width=2)
    f = font(34)
    y = 40
    for ln in wrap(d, b["title"].replace(" (Unabridged)", ""), f, W - 56)[:4]:
        d.text((28, y), ln, font=f, fill="#f4f1ea"); y += 44
    d.line([28, y + 8, 24 + 40, y + 8], fill="#f4f1ea", width=2)
    fa = font(19)
    d.text((28, H - 52), b["author"].split(",")[0], font=fa, fill="#e6e2d8")
    im.save(cdir / (b["id"] + ".jpg"), quality=82)
print(len(B), "books,", sum(b["hasCover"] for b in B), "covers; library", LIB_ID[:8])

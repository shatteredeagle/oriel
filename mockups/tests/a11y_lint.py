#!/usr/bin/env python3
"""Static accessibility check over qml/**: every interactive control must have a name a screen reader can say.

 - GlyphButton needs `tip:` (it becomes Accessible.name and the tooltip)
 - Button / ToolButton / RoundButton / MenuItem need `text:` or Accessible.name (or an Action)
 - Slider, ComboBox, TextField, TextArea, CheckBox, Switch, SpinBox need Accessible.name
 - ItemDelegate rows need Accessible.name (their text is a layout of labels, not a string)
Runs on source, not on the live tree, so it also covers pages that are not open in the tests.
"""
import pathlib, re, sys

root = pathlib.Path(__file__).resolve().parents[2] / "qml"
NEEDS_NAME = {"Slider", "ComboBox", "TextField", "TextArea", "CheckBox", "Switch", "SpinBox", "ItemDelegate"}
NEEDS_TEXT = {"Button", "ToolButton", "RoundButton", "MenuItem", "Segment"}
pat = re.compile(r"(?<![\w.])(GlyphButton|Slider|ComboBox|TextField|TextArea|CheckBox|Switch|SpinBox|ItemDelegate|Button|ToolButton|RoundButton|MenuItem|Segment)\s*\{")

def block(src, i):
    depth, j = 0, i
    while j < len(src):
        if src[j] == "{": depth += 1
        elif src[j] == "}":
            depth -= 1
            if depth == 0: return src[i:j + 1]
        j += 1
    return src[i:]

def own(b):
    """The block without nested typed children, so a child's name is not credited to its parent."""
    out, depth, i = [], 0, 0
    first = b.index("{")
    inner = b[first + 1:-1]
    res, d, k = [], 0, 0
    # drop nested `Type { ... }` blocks (capitalised identifier followed by a brace)
    while k < len(inner):
        m = re.compile(r"(?<![\w.])[A-Z]\w*(\.\w+)?\s*\{").match(inner, k)
        if m and d == 0:
            k += len(block(inner, m.end() - 1)) + (m.end() - 1 - k)
            continue
        if inner[k] == "{": d += 1
        elif inner[k] == "}": d -= 1
        if d == 0: res.append(inner[k])
        k += 1
    return "".join(res)

bad = []
for f in sorted(root.rglob("*.qml")):
    if "mock" in f.parts: continue
    src = f.read_text()
    for m in pat.finditer(src):
        if re.search(r"component\s+\w+\s*:\s*$", src[:m.start()]): continue     # a definition, checked where it is used
        kind = m.group(1)
        b = block(src, m.end() - 1)
        o = own(b)
        line = src.count("\n", 0, m.start()) + 1
        has_name = "Accessible.name" in o
        if kind == "GlyphButton" and "tip:" not in o: bad.append((f, line, kind))
        elif kind in NEEDS_TEXT and not (has_name or re.search(r"(^|\s)text\s*:", o) or "action:" in o): bad.append((f, line, kind))
        elif kind in NEEDS_NAME and not has_name: bad.append((f, line, kind))
for f, line, kind in bad:
    print(f"{f.relative_to(root.parent)}:{line}: {kind} has no accessible name")
print(f"a11y lint: {len(bad)} problem(s)")
sys.exit(1 if bad else 0)

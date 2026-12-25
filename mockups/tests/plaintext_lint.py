#!/usr/bin/env python3
"""Static check (R3S-4): server and EPUB text must not be rendered as markup.

A Label/Text whose `text:` is anything other than a literal needs `textFormat:` (PlainText).
ItemDelegate / MenuItem / Button / ToolButton / CheckBox ... rows with a non-literal `text:`
need a `contentItem:` (their built-in label has no text format, and an <img> in the text
crashes Qt in positionInlineImages). Literal strings, qsTr("literal") and choices between them are fine. A value that is
known to be app-owned text or a number (not server/book text) is exempted with a
`// plain-ok: <why>` comment inside the item.
Runs on source so it also covers pages the UI tests never open.
"""
import pathlib, re, sys

root = pathlib.Path(__file__).resolve().parents[2] / "qml"
LABELS = {"Label", "Text"}
CONTROLS = {"ItemDelegate", "MenuItem", "Button", "ToolButton", "CheckBox", "RadioButton", "Switch", "TabButton", "SwipeDelegate", "RoundButton"}
pat = re.compile(r"(?<![\w.])(Label|Text|ItemDelegate|MenuItem|Button|ToolButton|CheckBox|RadioButton|Switch|TabButton|SwipeDelegate|RoundButton)\s*\{")
literal = re.compile(r'^\s*(?:"(?:[^"\\]|\\.)*"|qsTr\(\s*"(?:[^"\\]|\\.)*"\s*\))\s*$')
child = re.compile(r"(?<![\w.])[A-Z]\w*(\.\w+)?\s*\{")


def block(src, i):
    depth = 0
    for j in range(i, len(src)):
        if src[j] == "{": depth += 1
        elif src[j] == "}":
            depth -= 1
            if depth == 0: return src[i:j + 1]
    return src[i:]


def own(b):
    """The block without nested typed children (a child's text is not the parent's)."""
    inner = b[b.index("{") + 1:-1]
    res, d, k = [], 0, 0
    while k < len(inner):
        m = child.match(inner, k) if d == 0 else None
        if m:
            k += len(block(inner, m.end() - 1)) + (m.end() - 1 - k)
            continue
        if inner[k] == "{": d += 1
        elif inner[k] == "}": d -= 1
        if d == 0: res.append(inner[k])
        k += 1
    return "".join(res)


def text_expr(o):
    m = re.search(r"(?:^|[\s;{])text\s*:\s*", o)
    if not m: return None
    i, depth, instr, out = m.end(), 0, None, []
    while i < len(o):
        c = o[i]
        if instr:
            out.append(c)
            if c == "\\" and i + 1 < len(o): out.append(o[i + 1]); i += 1
            elif c == instr: instr = None
        elif c in "\"'": instr = c; out.append(c)
        elif c in "([{": depth += 1; out.append(c)
        elif c in ")]}": depth -= 1; out.append(c)
        elif (c == ";" or c == "\n") and depth == 0:
            rest = o[i + 1:].lstrip()
            if c == ";" or not rest.startswith((".", "+", "?", ":", "||", "&&")): break
            out.append(c)
        else: out.append(c)
        i += 1
    return "".join(out)


def fixed_ui_text(expr):
    """True for a choice between literals (cond ? qsTr("a") : qsTr("b")) with no interpolated value."""
    if ".arg(" in expr: return False
    return re.search(r'qsTr\(\s*"|"', expr) is not None


def has(o, prop):
    return re.search(r"(^|[\s;{])" + prop + r"\s*:", o) is not None


bad = []
for f in sorted(root.rglob("*.qml")):
    if "mock" in f.parts: continue
    src = f.read_text()
    for m in pat.finditer(src):
        kind = m.group(1)
        o = own(block(src, m.end() - 1))
        expr = text_expr(o)
        if expr is None or literal.match(expr) or "plain-ok" in o: continue
        line = src.count("\n", 0, m.start()) + 1
        if kind in LABELS and not has(o, "textFormat"):
            bad.append((f, line, kind, "needs textFormat: Text.PlainText"))
        elif kind in CONTROLS and not has(o, "contentItem") and not fixed_ui_text(expr):
            bad.append((f, line, kind, "needs contentItem: Label { textFormat: Text.PlainText }"))
for f, line, kind, why in bad:
    print(f"{f.relative_to(root.parent)}:{line}: {kind} shows a non-literal text; {why}")
print(f"plaintext lint: {len(bad)} problem(s)")
sys.exit(1 if bad else 0)

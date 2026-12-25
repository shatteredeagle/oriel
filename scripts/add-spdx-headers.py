#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Add `SPDX-License-Identifier: MIT` to first-party source files that lack one.

Usage: scripts/add-spdx-headers.py [--write]     (default is a dry run that lists the files)

Only touches files under the listed roots, never generated or third-party trees. Idempotent.
A file that already mentions SPDX-License-Identifier anywhere in its first 10 lines is left alone.
Shebang lines stay on line 1; the header goes right after them.
"""
import os
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
SCAN = ["src", "qml", "tests", "scripts", "packaging", "cmake", "tools", "mockups/tests", "CMakeLists.txt"]
# build output, generated trees (fixtures and the rendered mockup assets carry their own notices; mockups/tests is scanned)
SKIP_DIRS = {"build", "dist", "fixtures", "mockups", ".git", "node_modules"}
SLASH = {".cpp", ".h", ".mm", ".qml", ".js", ".java", ".kt", ".gradle", ".rc"}
HASH = {".sh", ".ps1", ".cmake", ".py", ".nsi"}
TAG = "SPDX-License-Identifier: MIT"


def comment_for(path):
    base, ext = os.path.basename(path), os.path.splitext(path)[1]
    if ext in SLASH:
        return "// " + TAG
    if ext in HASH or base == "CMakeLists.txt":
        return "# " + TAG
    return None


def candidates():
    for entry in SCAN:
        full = os.path.join(ROOT, entry)
        if os.path.isfile(full):
            yield full
            continue
        for dirpath, dirnames, filenames in os.walk(full):
            dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
            for f in filenames:
                yield os.path.join(dirpath, f)


def main():
    write = "--write" in sys.argv
    changed = 0
    for path in sorted(candidates()):
        line = comment_for(path)
        if not line:
            continue
        with open(path, encoding="utf-8", newline="") as fh:
            text = fh.read()
        if "SPDX-License-Identifier" in "\n".join(text.split("\n")[:10]):
            continue
        nl = "\r\n" if "\r\n" in text else "\n"
        if text.startswith("#!"):
            first, _, rest = text.partition(nl)
            new = first + nl + line + nl + rest
        else:
            new = line + nl + text
        changed += 1
        print(("added   " if write else "would add ") + os.path.relpath(path, ROOT))
        if write:
            with open(path, "w", encoding="utf-8", newline="") as fh:
                fh.write(new)
    print(f"{changed} file(s) {'changed' if write else 'need a header'}")


if __name__ == "__main__":
    main()

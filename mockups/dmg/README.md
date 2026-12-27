# DMG installer window sketch

Option A (`background-a.png`, minimal, light) and option B (`background-b.png`, navy gradient from the app accent `#2a69ad` / `#6aa6e0` in `qml/components/Theme.qml`). Each has a `@2x` variant. `mock-a.png` / `mock-b.png` show the composed window with labels. Regenerate with `python3 mockups/dmg/make.py` from the repo root (Pillow).

Backgrounds are fixed images, so they do not follow Finder light/dark. Text contrast: A about 7.9:1, B about 13:1 (WCAG). Finder draws icon labels itself in the system text colour, so on option B labels may be dark on navy in Finder light mode. Prefer A, or lighten B's icon band if B is chosen.

## Window and coordinates (points)
- window_rect: (200, 120), size 660 x 400 (content area)
- icon_size 128; Oriel.app centre (180, 170); Applications centre (480, 170)
- LICENSE and THIRD-PARTY-NOTICES.md at (180, 560) and (480, 560): below the 400pt window, so off-view without scrolling
- hide extensions: `hide_extension = True`
- Optionally ship the licence files as dotfiles or under a hidden dir; off-view placement alone is the simplest.

## dmgbuild settings (settings.py)
```python
application = defines.get("app", "dist/Oriel.app")
files = [application, "LICENSE", "THIRD-PARTY-NOTICES.md"]
symlinks = {"Applications": "/Applications"}
background = "packaging/macos/dmg-background.tiff"
window_rect = ((200, 120), (660, 400))
icon_size = 128
text_size = 13
hide_extension = True
icon_locations = {"Oriel.app": (180, 170), "Applications": (480, 170),
                  "LICENSE": (180, 560), "THIRD-PARTY-NOTICES.md": (480, 560)}
format = "UDZO"
```
Run: `dmgbuild -s settings.py -D app=dist/Oriel.app "Oriel 0.2.2" dist/oriel.dmg`.
Retina: `tiffutil -cathidpicheck background.png background@2x.png -out background.tiff`.

## CI verdict
dmgbuild is on PyPI (`pip install dmgbuild`), macOS-only. Its docs say it does not use Finder or AppleScript (it writes .DS_Store directly), so it should work on a headless GitHub macOS runner. The docs do not state CI explicitly; confirm with one trial run. It would replace the `hdiutil create -srcfolder` step in `packaging/macos/build-dmg.sh`; sign the .app first, then sign/notarize the dmg.

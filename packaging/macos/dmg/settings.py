# SPDX-License-Identifier: MIT
# dmgbuild settings for the Oriel installer window (design B, see mockups/dmg/README.md). Used by make-dmg.sh:
#   dmgbuild -s settings.py -D app=... -D license=... -D notices=... -D background=... "<volume name>" out.dmg
# `defines` is injected by dmgbuild. Coordinates are points; the window content area is 660 x 400.
# Keep the icon positions in step with APP/APPS in mockups/dmg/make.py (they decide where the label band sits).
application = defines["app"]            # the .app; shown in the image as Oriel.app
files = [
    (application, "Oriel.app"),
    (defines["license"], "LICENSE"),
    (defines["notices"], "THIRD-PARTY-NOTICES.md"),
]
symlinks = {"Applications": "/Applications"}
hide_extensions = ["Oriel.app"]         # dmgbuild's name for hide_extension: the label reads "Oriel"
background = defines["background"]      # multi-resolution TIFF made from background.png + background@2x.png
window_rect = ((200, 120), (660, 400))
icon_size = 128
text_size = 13
default_view = "icon-view"
show_status_bar = False
show_tab_view = False
show_toolbar = False
show_pathbar = False
show_sidebar = False
icon_locations = {
    "Oriel.app": (180, 170),
    "Applications": (480, 170),
    # Below the 400 pt window: out of view unless the window is scrolled or enlarged.
    "LICENSE": (180, 560),
    "THIRD-PARTY-NOTICES.md": (480, 560),
}
format = "UDZO"

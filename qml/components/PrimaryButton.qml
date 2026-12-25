// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls

// The filled call-to-action button. Under the phone's Basic style a `highlighted` Button is filled with palette.dark
// (the separator grey in the phone palette) and its label is palette.brightText (white): 1.5:1 in light mode, 2.6:1 in
// dark. This one is filled with Theme.highlight and its label is Theme.highlightedText, both >= 4.5:1 in both schemes
// (checked by mockups/tests/tst_button_contrast.qml). On the desktop (Fusion) the palette is left alone.
Button {
    id: root
    highlighted: true
    Binding { target: root; property: "palette.dark"; value: Theme.highlight; when: Theme.useTokens }
    Binding { target: root; property: "palette.brightText"; value: Theme.highlightedText; when: Theme.useTokens }
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding, Theme.isMobile ? Theme.touchMin : 0)
}

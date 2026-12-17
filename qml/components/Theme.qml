// SPDX-License-Identifier: MIT
pragma Singleton
import QtQuick

// Thin wrapper over SystemPalette so views never hard-code colours.
// Everything is derived from the system palette; light/dark follows the OS.
QtObject {
    id: theme

    readonly property SystemPalette sys: SystemPalette { colorGroup: SystemPalette.Active }

    readonly property color window: sys.window
    readonly property color base: sys.base
    readonly property color alternateBase: sys.alternateBase
    readonly property color text: sys.windowText
    readonly property color highlight: sys.highlight
    readonly property color highlightedText: sys.highlightedText
    readonly property color secondaryText: Qt.alpha(sys.windowText, 0.62)
    readonly property color separator: Qt.alpha(sys.windowText, 0.16)
    readonly property color hover: Qt.alpha(sys.windowText, 0.07)
    // Sidebar sits one step away from the window colour, like native source lists.
    readonly property color sidebar: Qt.darker(sys.window, 1.04)
    readonly property color coverEdge: Qt.alpha("black", 0.22)
    // The one semantic colour outside the palette: inline error text.
    readonly property color error: Qt.lighter(Qt.rgba(0.78, 0.18, 0.18, 1), isDark ? 1.45 : 1.0)
    readonly property bool isDark: sys.window.hslLightness < 0.5

    // Spacing unit and type scale (relative to the system font).
    readonly property int u: 8
    readonly property real basePt: Qt.application.font.pointSize > 0 ? Qt.application.font.pointSize : 10
    readonly property real smallPt: basePt * 0.9
    readonly property real titlePt: basePt * 1.45
    readonly property real largePt: basePt * 1.9
}

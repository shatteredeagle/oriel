// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Shapes

// Monochrome line icon drawn from SVG path data on a 24x24 grid, so icons
// match the system text colour in light and dark and need no icon theme.
Item {
    id: root
    property string name
    property color color: Theme.text
    property real stroke: 1.8
    property string badge: "30"        // seconds shown inside the skip arrows
    implicitWidth: 20
    implicitHeight: 20

    readonly property var defs: ({
        "play":     { d: "M8 5.5 L19 12 L8 18.5 Z", fill: true },
        "pause":    { d: "M7 5 H10.5 V19 H7 Z M13.5 5 H17 V19 H13.5 Z", fill: true },
        "back":     { d: "M12 5.5 A7.5 7.5 0 1 1 6.6 7.9 M12 2.2 L8.6 5.5 L12 8.8" },
        "fwd":      { d: "M12 5.5 A7.5 7.5 0 1 0 17.4 7.9 M12 2.2 L15.4 5.5 L12 8.8" },
        "grid":     { d: "M4 4 H10.5 V10.5 H4 Z M13.5 4 H20 V10.5 H13.5 Z M4 13.5 H10.5 V20 H4 Z M13.5 13.5 H20 V20 H13.5 Z" },
        "list":     { d: "M9 7 H20 M9 12 H20 M9 17 H20 M4.5 7 H4.6 M4.5 12 H4.6 M4.5 17 H4.6" },
        "chapters": { d: "M4 6 H20 M4 12 H15 M4 18 H18" },
        "search":   { d: "M10.5 4 A6.5 6.5 0 1 1 10.4 4 Z M15.5 15.5 L20 20" },
        "moon":     { d: "M20 14.5 A8 8 0 1 1 9.5 4 A6.5 6.5 0 0 0 20 14.5 Z" },
        "bookmark": { d: "M7 4 H17 V20 L12 16 L7 20 Z" },
        "sidebar":  { d: "M4 5 H20 V19 H4 Z M10 5 V19" },
        "down":     { d: "M6 9.5 L12 15.5 L18 9.5" },
        "plus":     { d: "M12 5 V19 M5 12 H19" },
        "close":    { d: "M6 6 L18 18 M18 6 L6 18" },
        "sort":     { d: "M4 7 H20 M4 12 H15 M4 17 H10" },
        "download": { d: "M12 4 V15 M7 10.5 L12 15.5 L17 10.5 M5 20 H19" },
        "trash":    { d: "M5 7 H19 M9.5 7 V4.5 H14.5 V7 M7 7 L8 20 H16 L17 7 M10.5 11 V16 M13.5 11 V16" },
        "check":    { d: "M5 12.5 L10 17.5 L19 7" },
        // speaker: body plus 0..3 sound waves (volume glyphs) or a cross (muted)
        "vol-muted": { d: "M3.5 9.5 H7 L11.5 5.5 V18.5 L7 14.5 H3.5 Z M15.5 9.5 L20.5 14.5 M20.5 9.5 L15.5 14.5" },
        "vol-low":   { d: "M3.5 9.5 H7 L11.5 5.5 V18.5 L7 14.5 H3.5 Z M14.8 9.5 A3.6 3.6 0 0 1 14.8 14.5" },
        "vol-med":   { d: "M3.5 9.5 H7 L11.5 5.5 V18.5 L7 14.5 H3.5 Z M14.8 9.5 A3.6 3.6 0 0 1 14.8 14.5 M17.3 7.2 A7 7 0 0 1 17.3 16.8" },
        "vol-high":  { d: "M3.5 9.5 H7 L11.5 5.5 V18.5 L7 14.5 H3.5 Z M14.8 9.5 A3.6 3.6 0 0 1 14.8 14.5 M17.3 7.2 A7 7 0 0 1 17.3 16.8 M19.8 5 A10 10 0 0 1 19.8 19" },
        // open book with sound waves coming out of it (Read Along)
        "ebook":    { d: "M3 6.5 Q7.5 5 12 7 Q16.5 5 21 6.5 V18.5 Q16.5 17 12 19 Q7.5 17 3 18.5 Z M12 7 V19" },
        "headphones": { d: "M4 15.5 V12 A8 8 0 0 1 20 12 V15.5 M4 14 H7.5 V19.5 H4 Z M16.5 14 H20 V19.5 H16.5 Z" },
        "readalong": { d: "M2.5 6.6 Q5.2 5.6 8 7 V18.6 Q5.2 17.4 2.5 18.4 Z M8 7 Q10.8 5.6 13.5 6.6 V18.4 Q10.8 17.4 8 18.6 M16.6 9.8 A3.5 3.5 0 0 1 16.6 15 M19.4 7.5 A7 7 0 0 1 19.4 17.3" },
        "up":       { d: "M6 14.5 L12 8.5 L18 14.5" },
        // phone shell (mobile/): tabs, back, chevron, connectivity, retry
        "home":     { d: "M4 11 L12 4 L20 11 M6 9.5 V20 H10 V14 H14 V20 H18 V9.5" },
        "shelf":    { d: "M4.5 4 H9 V20 H4.5 Z M10.5 4 H15 V20 H10.5 Z M16.5 5.5 L20.5 4.5 L23 19 L18.8 20 Z" },
        "sliders":  { d: "M4 7 H20 M4 17 H20 M9 4.5 V9.5 M15 14.5 V19.5" },
        // a screen with the cast waves in its corner (the Cast button), and a phone outline ("This device")
        "cast":     { d: "M3.5 8 V6 A1.5 1.5 0 0 1 5 4.5 H19 A1.5 1.5 0 0 1 20.5 6 V18 A1.5 1.5 0 0 1 19 19.5 H14 M3.5 12 A7.5 7.5 0 0 1 11 19.5 M3.5 15.8 A3.7 3.7 0 0 1 7.2 19.5 M3.5 19.5 H3.6" },
        "phone":    { d: "M8 3.5 H16 A1.5 1.5 0 0 1 17.5 5 V19 A1.5 1.5 0 0 1 16 20.5 H8 A1.5 1.5 0 0 1 6.5 19 V5 A1.5 1.5 0 0 1 8 3.5 Z M11 17.5 H13" },
        "arrow-left": { d: "M19 12 H5 M11 6 L5 12 L11 18" },
        "chevron-right": { d: "M9 6 L15 12 L9 18" },
        "wifi":     { d: "M2.5 9 A14 14 0 0 1 21.5 9 M5.5 12.5 A9.5 9.5 0 0 1 18.5 12.5 M8.7 16 A5 5 0 0 1 15.3 16 M12 19.5 H12.1" },
        "retry":    { d: "M19.5 12 A7.5 7.5 0 1 1 17.3 6.7 M19.5 3.5 V8 H15" },
        "more":     { d: "M12 5.5 H12.1 M12 12 H12.1 M12 18.5 H12.1" },
        "prevch":   { d: "M5 5 H7.5 V19 H5 Z M19 5.5 V18.5 L9 12 Z", fill: true },
        "nextch":   { d: "M16.5 5 H19 V19 H16.5 Z M5 5.5 V18.5 L15 12 Z", fill: true }
    })
    readonly property var def: defs[name] || { d: "" }
    readonly property bool skip: name === "back" || name === "fwd"
    readonly property real s: Math.min(width, height) / 24

    Shape {
        width: 24; height: 24
        x: (root.width - 24 * root.s) / 2
        y: (root.height - 24 * root.s) / 2
        scale: root.s
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.GeometryRenderer
        ShapePath {
            strokeColor: root.def.fill ? "transparent" : root.color
            strokeWidth: root.def.fill ? 0 : root.stroke
            fillColor: root.def.fill ? root.color : "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.def.d }
        }
    }
    // "30" inside the skip arrows
    Text {
        textFormat: Text.PlainText
        visible: root.skip
        anchors.centerIn: parent
        anchors.verticalCenterOffset: root.height * 0.07
        text: root.badge
        color: root.color
        font.pixelSize: Math.round(root.height * (root.badge.length > 2 ? 0.28 : 0.34))
        font.bold: true
    }
}

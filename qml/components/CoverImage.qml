// SPDX-License-Identifier: MIT
import QtQuick
import "Fmt.js" as Fmt

// Book cover. Shows the real image when coverUrl loads; otherwise a
// typographic placeholder (solid colour + title) so the layout never has holes.
Item {
    id: root
    property string title
    property string author
    property url source
    property real radius: 3
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Cover of %1").arg(Fmt.cleanTitle(title))

    Rectangle {
        id: placeholder
        anchors.fill: parent
        radius: root.radius
        color: Fmt.coverColor(root.title)
        visible: img.status !== Image.Ready
        clip: true

        // tiny covers (list rows): a single initial reads better than 6px type
        Text {
            visible: placeholder.width < 60
            anchors.centerIn: parent
            text: Fmt.mainTitle(root.title).replace(/^(the|a|an)\s+/i, "").charAt(0).toUpperCase()
            color: "#f2f2f2"
            font.pixelSize: Math.round(placeholder.width * 0.5)
            font.bold: true
        }
        Column {
            visible: placeholder.width >= 60
            x: parent.width * 0.09
            y: parent.height * 0.1
            width: parent.width * 0.82
            spacing: parent.height * 0.04
            Text {
                width: parent.width
                text: Fmt.mainTitle(root.title)
                color: "#f2f2f2"
                font.pixelSize: Math.max(8, Math.round(placeholder.width * 0.12))
                font.bold: true
                wrapMode: Text.WordWrap
                maximumLineCount: 4
                elide: Text.ElideRight
                lineHeight: 1.05
            }
            Rectangle { width: placeholder.width * 0.16; height: 1; color: Qt.alpha("#ffffff", 0.55) }
        }
        Text {
            x: parent.width * 0.09
            width: parent.width * 0.82
            anchors.bottom: parent.bottom
            anchors.bottomMargin: parent.height * 0.08
            text: Fmt.authors(root.author).join(", ")
            color: Qt.alpha("#ffffff", 0.78)
            font.pixelSize: Math.max(7, Math.round(placeholder.width * 0.07))
            elide: Text.ElideRight
            visible: placeholder.width >= 90
        }
    }
    Image {
        id: img
        anchors.fill: parent
        source: root.source
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        visible: status === Image.Ready
    }
    // hairline edge so light covers do not bleed into a light background
    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: "transparent"
        border.width: 1
        border.color: Theme.coverEdge
    }
}

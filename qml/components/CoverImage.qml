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
    // Ask the server for a cover sized to what is shown (ABS: /api/items/{id}/cover?width=N; the original can be huge, or a
    // small one gets decoded at full size anyway), rounded up to 128 px steps so a card, the mini player and Now Playing
    // do not each fetch a different size. The decode size follows too, on the desktop as well (a 2400 px cover shown at
    // 160 px was a 23 MB texture per tile).
    readonly property real wantPx: Math.min(1600, Math.ceil(Math.max(width, height) * Screen.devicePixelRatio / 128) * 128)
    readonly property url requestSource: {
        if (wantPx <= 0) return source
        const u = source.toString()
        if (u.indexOf("/api/items/") < 0 || u.indexOf("/cover") < 0 || /[?&]width=/.test(u)) return source
        return u + (u.indexOf("?") < 0 ? "?" : "&") + "width=" + wantPx
    }
    readonly property int decodeWidth: wantPx > 0 ? wantPx : 0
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
            textFormat: Text.PlainText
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
                textFormat: Text.PlainText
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
            textFormat: Text.PlainText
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
        source: root.requestSource
        smooth: true
        mipmap: Theme.isMobile
        asynchronous: true
        // A downloaded cover is the original file, which can be several thousand px tall: decode it at the size it is shown
        // (the server path asks for ?width=N instead). The full-size texture was also drawn blank in the Downloads list.
        sourceSize.width: root.decodeWidth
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

// SPDX-License-Identifier: MIT
// THROWAWAY A0 spike UI: logs what the platform gives us for palette (Q3) and font scale (Q4).
import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: win
    visible: true
    width: 360; height: 640
    color: pal.window
    SystemPalette { id: pal; colorGroup: SystemPalette.Active }
    function dump(why) {
        console.log("ORIELSPIKE QML " + why + " palette window=" + pal.window + " windowText=" + pal.windowText
                    + " base=" + pal.base + " highlight=" + pal.highlight + " colorScheme=" + Application.styleHints.colorScheme
                    + " | font.pixelSize=" + Qt.application.font.pixelSize + " pointSize=" + Qt.application.font.pointSize
                    + " family=" + Qt.application.font.family + " | dpr=" + Screen.devicePixelRatio + " w=" + width + " h=" + height
                    + " safeTop=" + win.SafeArea.margins.top)
    }
    Component.onCompleted: dump("completed")
    Connections { target: Application.styleHints; function onColorSchemeChanged() { win.dump("colorSchemeChanged") } }
    Connections { target: Application; function onFontChanged() { win.dump("fontChanged") } }
    Column {
        anchors.centerIn: parent
        spacing: 12
        Label { text: "Oriel A0 spike"; font.bold: true; color: pal.windowText }
        Label { text: "pixelSize " + Qt.application.font.pixelSize; color: pal.windowText }
        Label { text: "scheme " + Application.styleHints.colorScheme; color: pal.windowText }
        Button { text: "dump"; onClicked: win.dump("button") }
    }
}

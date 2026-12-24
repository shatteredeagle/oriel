// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Volume slider opened from the speaker button in the transport bar: percentage on top,
// a vertical slider, and a mute toggle underneath. Same Popup setup as ChapterPopup.
Popup {
    id: pop
    property QtObject player
    readonly property int percent: player ? Math.round(player.volume * 100) : 0
    readonly property bool muted: player ? player.muted : false
    padding: 8
    // Not modal, so M and Ctrl+Up / Ctrl+Down keep working while it is open. Pressing the speaker
    // button (its parent) is not "outside": the button's own click closes the popup, so it does not
    // close on the press and then reopen on the click.
    modal: false
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    onOpened: slider.forceActiveFocus()

    contentItem: ColumnLayout {
        spacing: 6
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("Volume")

        Label {
            textFormat: Text.PlainText
            id: pct
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: pctWidth.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("%1%").arg(pop.percent)
            color: pop.muted ? Theme.secondaryText : palette.text
            font.features: { "tnum": 1 }
            Accessible.ignored: true
            TextMetrics { id: pctWidth; text: qsTr("100%"); font: pct.font }
        }
        Slider {
            id: slider
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredHeight: 120
            orientation: Qt.Vertical
            from: 0; to: 1
            stepSize: 0.05
            wheelEnabled: true
            opacity: pop.muted ? 0.5 : 1
            value: pop.player ? pop.player.volume : 0
            onMoved: pop.player.setVolume(value)
            Accessible.name: qsTr("Volume")
            Accessible.description: pop.muted ? qsTr("%1 percent, muted").arg(pop.percent) : qsTr("%1 percent").arg(pop.percent)
        }
        GlyphButton {
            id: muteBtn
            Layout.alignment: Qt.AlignHCenter
            glyph: pop.muted ? "vol-muted" : "vol-high"
            glyphSize: 18
            tip: qsTr("Mute")
            checkable: true
            checked: pop.muted
            Accessible.role: Accessible.CheckBox
            Accessible.checked: checked
            onToggled: pop.player.setMuted(checked)
        }
    }
}

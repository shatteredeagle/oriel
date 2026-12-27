// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Fmt.js" as Fmt

// elapsed | slider | remaining, for the whole book.
// Phone (`touch`): a 48 dp tall finger target with a draggable thumb and a time bubble
// above it while dragging, the times under the track. With `chapterScale` the scale is the
// current chapter (a 12 hour book on a 300 dp slider is unusable): the thumb, the bubble and
// both times are relative to the chapter. The player is seeked when the finger lifts.
RowLayout {
    id: root
    property QtObject player
    property int skipBack: 30
    property int skipForward: 30
    property bool touch: Theme.isMobile === true
    property bool chapterScale: false
    property string caption: ""          // touch: a small name between the two times ("Chapter"), hidden when there is no room
    spacing: 10

    // scale of the track, in book seconds
    readonly property bool _chapterOk: chapterScale && player && player.chapterEndSec > player.chapterStartSec
    readonly property real lo: _chapterOk ? player.chapterStartSec : 0
    readonly property real hi: _chapterOk ? player.chapterEndSec : (player && player.durationSec > 0 ? player.durationSec : 1)
    readonly property Slider activeSlider: touch ? tslider : slider
    // the position the thumb shows: the finger while dragging, the player otherwise
    readonly property real shown: activeSlider.pressed ? activeSlider.value : (player ? player.positionSec : 0)
    readonly property real elapsed: Math.max(0, Math.min(hi - lo, shown - lo))
    readonly property real remaining: Math.max(0, hi - Math.max(lo, shown))
    // the second the finger is on, as seconds into the scale (for the bubble and tests)
    readonly property bool dragging: activeSlider.pressed
    readonly property alias touchSlider: tslider
    readonly property alias timeBubble: bubble

    // TalkBack / switch access "increase" and "decrease" on the touch slider
    function accessibleIncrease() { player.skip(skipForward) }
    function accessibleDecrease() { player.skip(-skipBack) }

    Label {
        textFormat: Text.PlainText
        visible: !root.touch
        text: Fmt.clock(root.shown)
        color: Theme.secondaryText
        font.pointSize: Theme.smallPt
        font.features: { "tnum": 1 }
        Layout.minimumWidth: metrics.advanceWidth("00:00:00")
        horizontalAlignment: Text.AlignRight
        Accessible.ignored: true
    }
    Slider {
        id: slider
        visible: !root.touch
        Layout.fillWidth: true
        from: root.lo
        to: root.hi
        // follows the player, except while the handle is held: a position update must not pull it back mid-drag (R3U-16)
        Binding { target: slider; property: "value"; value: root.player ? root.player.positionSec : 0; when: !slider.pressed; restoreMode: Binding.RestoreNone }
        property real dragValue: 0
        onMoved: dragValue = value
        enabled: root.player && root.player.hasBook
        stepSize: 30
        focusPolicy: Qt.StrongFocus
        Accessible.name: qsTr("Playback position")
        Accessible.description: qsTr("%1 of %2").arg(Fmt.clock(root.shown)).arg(Fmt.clock(to))
        Accessible.onIncreaseAction: root.accessibleIncrease()
        Accessible.onDecreaseAction: root.accessibleDecrease()
        onPressedChanged: { if (pressed) dragValue = value; else if (!root.touch) root.player.seek(dragValue) }
        // A click beside the handle must not jump (too easy to do by accident): only a grab of the handle drags, unless the
        // user turned on Settings > "Click the progress bar to seek".
        MouseArea {
            objectName: "seekGuard"
            z: 10
            anchors.fill: parent
            enabled: !Theme.tapToSeek
            onPressed: mouse => { mouse.accepted = Math.abs(mouse.x - (slider.handle.x + slider.handle.width / 2)) > slider.handle.width / 2 + 8 }
        }
        Keys.onLeftPressed: root.player.skip(-root.skipBack)
        Keys.onRightPressed: root.player.skip(root.skipForward)
        ServerMarker {
            objectName: "serverMarker"
            player: root.player; lo: root.lo; hi: root.hi
            trackLeft: slider.leftPadding + slider.handle.width / 2
            trackSpan: slider.availableWidth - slider.handle.width
        }
    }
    Label {
        textFormat: Text.PlainText
        visible: !root.touch
        text: "-" + Fmt.clock(Math.max(0, (root.player ? root.player.durationSec : 0) - root.shown))
        color: Theme.secondaryText
        font.pointSize: Theme.smallPt
        font.features: { "tnum": 1 }
        Layout.minimumWidth: metrics.advanceWidth("-00:00:00")
        Accessible.ignored: true
    }

    // ---- touch --------------------------------------------------------
    Item {
        id: tbox
        visible: root.touch
        Layout.fillWidth: true
        implicitHeight: 48 + 10
        Slider {
            id: tslider
            x: 0; y: 0
            width: parent.width; height: 48
            from: root.lo
            to: root.hi
            // follows the player, except while the handle is held: a position update must not pull it back mid-drag (R3U-16)
            Binding { target: tslider; property: "value"; value: root.player ? root.player.positionSec : 0; when: !tslider.pressed; restoreMode: Binding.RestoreNone }
            property real dragValue: 0
            onMoved: dragValue = value
            enabled: root.player && root.player.hasBook
            stepSize: 0
            leftPadding: 12; rightPadding: 12     // the thumb may overhang the ends by its radius
            focusPolicy: Qt.StrongFocus
            Accessible.role: Accessible.Slider
            Accessible.name: root.chapterScale ? qsTr("Chapter position") : qsTr("Playback position")
            Accessible.description: qsTr("%1 of %2").arg(Fmt.clock(root.elapsed)).arg(Fmt.clock(root.hi - root.lo))
            Accessible.onIncreaseAction: root.accessibleIncrease()
            Accessible.onDecreaseAction: root.accessibleDecrease()
            onPressedChanged: { if (pressed) dragValue = value; else if (root.touch) root.player.seek(dragValue) }
            MouseArea {
                objectName: "seekGuard"
                z: 10
                anchors.fill: parent
                enabled: !Theme.tapToSeek
                onPressed: mouse => { mouse.accepted = Math.abs(mouse.x - (tslider.handle.x + tslider.handle.width / 2)) > tslider.handle.width / 2 + 14 }
            }
            background: Item {
                x: tslider.leftPadding; y: 0
                width: tslider.availableWidth; height: 48
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width; height: 4; radius: 2
                    color: Theme.separator
                    Rectangle { width: tslider.visualPosition * parent.width; height: parent.height; radius: 2; color: Theme.highlight }
                }
            }
            handle: Rectangle {
                x: tslider.leftPadding + tslider.visualPosition * (tslider.availableWidth - width)
                y: (48 - height) / 2
                width: tslider.pressed ? 26 : 20; height: width; radius: width / 2
                color: Theme.highlight
                border.width: 2; border.color: Theme.base
                Behavior on width { NumberAnimation { duration: Theme.ms(80) } }
            }
        }
        ServerMarker {
            objectName: "serverMarker"
            y: 0; height: 48
            player: root.player; lo: root.lo; hi: root.hi
            trackLeft: tslider.leftPadding + 10
            trackSpan: tslider.availableWidth - 20
        }
        // time bubble above the thumb while the finger is down
        Rectangle {
            id: bubble
            visible: tslider.pressed
            z: 2
            width: bubbleLabel.implicitWidth + 20; height: 30; radius: 15
            color: Theme.highlight
            y: -height - 4
            x: Math.max(0, Math.min(tbox.width - width, tslider.handle.x + tslider.handle.width / 2 - width / 2))
            Label {
                textFormat: Text.PlainText
                id: bubbleLabel
                anchors.centerIn: parent
                text: Fmt.clock(root.elapsed)
                color: Theme.highlightedText
                font.features: { "tnum": 1 }
                Accessible.ignored: true
            }
        }
        Label {
            textFormat: Text.PlainText
            id: elapsedLabel
            x: 12; y: 48 - 10
            text: Fmt.clock(root.elapsed)
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
            font.features: { "tnum": 1 }
            Accessible.ignored: true
        }
        Label {
            textFormat: Text.PlainText
            id: remainingLabel
            x: parent.width - width - 12; y: 48 - 10
            text: "-" + Fmt.clock(root.remaining)
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
            font.features: { "tnum": 1 }
            Accessible.ignored: true
        }
        Label {
            textFormat: Text.PlainText
            x: elapsedLabel.x + elapsedLabel.width + 8; y: elapsedLabel.y
            width: remainingLabel.x - 8 - x
            visible: root.caption.length > 0 && width >= implicitWidth
            horizontalAlignment: Text.AlignHCenter
            text: root.caption
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
            font.capitalization: Font.AllUppercase
            font.letterSpacing: 0.6
            Accessible.ignored: true
        }
    }
    FontMetrics { id: metrics; font.pointSize: Theme.smallPt }
}

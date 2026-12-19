// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::PlatformServices (the `platform` context property): the system font scale and the app-info page.
QtObject {
    property real fontScale: 1.0
    property bool canOpenAppInfo: true
    property int appInfoOpened: 0
    function openAppInfo() { appInfoOpened++ }
    property bool keepScreenOn: false
    property int keepScreenOnCalls: 0
    function setKeepScreenOn(on) { keepScreenOn = on; keepScreenOnCalls++ }
    function refresh() {}
}

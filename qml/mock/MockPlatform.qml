// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::PlatformServices (the `platform` context property): the system font scale and the app-info page.
QtObject {
    property real fontScale: 1.0
    property bool canOpenAppInfo: true
    property int appInfoOpened: 0
    function openAppInfo() { appInfoOpened++ }
    property bool canShareText: true
    property string lastShared: ""
    property var announcements: []
    function shareText(text, title) { lastShared = text }
    function announce(text) { announcements = announcements.concat([text]) }
    property bool keepScreenOn: false
    property int keepScreenOnCalls: 0
    function setKeepScreenOn(on) { keepScreenOn = on; keepScreenOnCalls++ }
    property bool notificationsOn: true
    property int notificationSettingsOpened: 0
    function notificationsEnabled() { return notificationsOn }
    function openNotificationSettings() { notificationSettingsOpened++; return true }
    function refresh() {}
}

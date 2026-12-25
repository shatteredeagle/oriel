// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::AppInfo (the `appInfo` context property): the version shown in Settings, About.
QtObject {
    property string version: "0.2.0"
    property string buildId: "a1b2c3d"
    readonly property string fullVersion: buildId.length ? version + "+" + buildId : version
    readonly property string displayName: "Oriel " + version
    readonly property string copyText: "Oriel " + fullVersion
    readonly property string logHeader: "Oriel " + fullVersion
    function thirdPartyNotices() { return "# Third-party notices\n\nQt (LGPL-3.0)" }
}

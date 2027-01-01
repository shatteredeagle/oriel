// SPDX-License-Identifier: MIT
import QtQuick
import QtQml
import "mobile"

// Production entry point (loaded as OrielUi/Main by src/app/main.cpp).
// main.cpp publishes the C++ objects as context properties `library`,
// `player`, `session`. AppWindow has properties of the same names, so they are
// read here, outside its scope, and handed in. For UI work without the
// backend use mock/MockMain.qml, which passes stand-ins with the same names.
//
// The shell: MobileWindow (phone and tablet, qml/mobile/) on Android and iOS, or on any platform when the
// environment has ORIEL_UI=mobile (main.cpp publishes it as `oriel_ui`), so the phone UI runs in a desktop window.
// Everything else gets the desktop AppWindow.
QtObject {
    id: root
    readonly property QtObject lib: library
    readonly property QtObject ply: player
    readonly property QtObject ses: session
    // not published by main.cpp yet (docs/contract-requests.md): the UI copes with null
    readonly property QtObject dls: typeof downloads !== "undefined" ? downloads : null
    readonly property QtObject rdr: typeof reader !== "undefined" ? reader : null
    readonly property QtObject crs: typeof cross !== "undefined" ? cross : null
    readonly property QtObject syn: typeof sync !== "undefined" ? sync : null
    readonly property QtObject cst: typeof cast !== "undefined" ? cast : null   // null in a core without casting
    readonly property QtObject inv: typeof invites !== "undefined" ? invites : null   // abp::InviteIntake: invite links and the paste field
    readonly property QtObject plat: typeof platform !== "undefined" ? platform : null
    readonly property QtObject inf: typeof appInfo !== "undefined" ? appInfo : null
    readonly property QtObject upd: typeof updates !== "undefined" ? updates : null   // abp::UpdateChecker (UI process); null in mock mode of older harnesses
    readonly property bool mobile: Qt.platform.os === "android" || Qt.platform.os === "ios"
                                   || (typeof oriel_ui !== "undefined" && oriel_ui === "mobile")

    property Instantiator desktopShell: Instantiator {
        active: !root.mobile
        delegate: AppWindow {
            library: root.lib
            player: root.ply
            session: root.ses
            downloads: root.dls
            reader: root.rdr
            cross: root.crs
            sync: root.syn
            updater: root.upd
        }
    }
    property Instantiator mobileShell: Instantiator {
        active: root.mobile
        delegate: MobileWindow {
            library: root.lib
            player: root.ply
            session: root.ses
            downloads: root.dls
            reader: root.rdr
            cross: root.crs
            sync: root.syn
            cast: root.cst
            platform: root.plat
            appInfo: root.inf
            updater: root.upd
            invites: root.inv
        }
    }
}

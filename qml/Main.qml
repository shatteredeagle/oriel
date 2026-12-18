// SPDX-License-Identifier: MIT
import QtQuick

// Production entry point (loaded as OrielUi/Main by src/app/main.cpp).
// main.cpp publishes the C++ objects as context properties `library`,
// `player`, `session`. AppWindow has properties of the same names, so they are
// read here, outside its scope, and handed in. For UI work without the
// backend use mock/MockMain.qml, which passes stand-ins with the same names.
QtObject {
    id: root
    readonly property QtObject lib: library
    readonly property QtObject ply: player
    readonly property QtObject ses: session
    // not published by main.cpp yet (docs/contract-requests.md): the UI copes with null
    readonly property QtObject dls: typeof downloads !== "undefined" ? downloads : null
    readonly property QtObject rdr: typeof reader !== "undefined" ? reader : null

    property AppWindow window: AppWindow {
        library: root.lib
        player: root.ply
        session: root.ses
        downloads: root.dls
        reader: root.rdr
    }
}

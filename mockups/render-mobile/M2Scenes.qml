// SPDX-License-Identifier: MIT
import QtQuick
import "../tests"

// Scenes for the phone library, title page and sheets (M2). See render-mobile/main.cpp.
M2Host {
    id: scenes
    readonly property var sceneNames: [
        "library-grid", "library-list", "library-chips", "library-search", "library-empty", "library-series", "library-authors",
        "library-series-page", "library-sort", "library-sheet-audio", "library-sheet-merged", "library-sheet-ebook",
        "book-audio", "book-continue", "book-merged", "book-ebook", "book-series", "book-sheet"]
    readonly property var sizes: ({ phone: [360, 800], tablet: [840, 1280] })

    function reset() {
        closeSheet()
        reader.available = false
        downloads.removeAll()
        seed()
        query = ""; section = "books"; viewMode = "grid"; statusFilter = "all"
        library.sortKey = 0; library.sortDescending = false
        showLibrary()
    }
    function settleLibrary(fn) { var p = activePage; fn(p) }
    function applyScene(name) {
        switch (name) {
        case "library-grid": break
        case "library-list": activePage.viewMode = "list"; break
        case "library-chips": activePage.viewMode = "list"; activePage.statusFilter = "progress"; break
        case "library-search": activePage.focusSearch(); activePage.searchField.text = "format:ebook"; activePage.viewMode = "list"; break
        case "library-empty": downloads.removeAll(); activePage.statusFilter = "downloaded"; break
        case "library-series": activePage.section = "series"; break
        case "library-authors": activePage.section = "authors"; break
        case "library-series-page": showGroup("series", "Oz"); activePage.viewMode = "list"; break
        case "library-sort": activePage.openSortSheet(); break
        case "library-sheet-audio": activePage.openBookSheet(bid("Moby")); break
        case "library-sheet-merged": activePage.openBookSheet(bid("The Prince")); break
        case "library-sheet-ebook": activePage.openBookSheet(bid("Emma")); break
        case "book-audio": showBook(bid("Moby")); break
        case "book-continue": showBook(bid("Frankenstein")); break
        case "book-merged": reader.available = true; showBook(bid("The Prince")); break
        case "book-ebook": showBook(bid("Emma")); break
        case "book-series": showBook(bid("Ozma")); break
        case "book-sheet": showBook(bid("Pride")); activePage.openMore(); break
        }
    }
}

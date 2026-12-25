import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"
import "../../qml/mobile"

// Long press / right click on a book tile opens the options menu: phone Home shelves and library grid (BookSheet),
// desktop grid (BookMenu, touch long press). A tap still opens the book.
TestCase {
    id: tc
    name: "BookTileMenu"
    when: windowShown

    Component { id: hostC; M2Host {} }
    Component { id: homeC; HomePage {} }
    Component { id: deskC; MockMain {} }
    Component { id: menuC; BookMenu {} }

    function walk(item, fn) { fn(item); for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn) }
    function find(root, objectName) { var out = null; walk(root, function (it) { if (!out && it.objectName === objectName) out = it }); return out }
    function keys(sheet) { return sheet.entries.map(function (e) { return e.key }) }

    // a Home page inside the M2Host shell (its mock library, player, downloads and window contract)
    function home() {
        var a = createTemporaryObject(hostC, null)
        verify(a)
        hostRef = a
        a.width = 360; a.height = 800
        waitForRendering(a.contentItem)
        var h = homeC.createObject(a.contentItem, { library: a.library, player: a.player, session: a.session, downloads: a.downloads,
                                                     reader: a.reader, win: a, width: 360, height: 800, z: 5 })
        verify(h)
        waitForRendering(h)
        return { host: a, page: h }
    }
    function firstCard(t) {
        var cards = []
        walk(t.page, function (it) { if (it.objectName === "tileMore") cards.push(it.parent) })
        verify(cards.length > 0, "cards exist")
        return cards[0]
    }
    function longPress(item, x, y) {
        mousePress(item, x, y)
        // hold past the platform's press-and-hold interval, then keep holding until the handler has really fired
        // (a loaded CI runner can fire the timer late), instead of trusting one fixed wait
        wait(Qt.styleHints.mousePressAndHoldInterval + 200)
        tryVerify(function () { return !!tc.hostRef.sheet }, 5000, "the press-and-hold fired")
        mouseRelease(item, x, y)
    }
    property var hostRef: null

    function test_home_long_press_opens_the_sheet_and_tap_still_opens() {
        var t = home(), a = t.host
        var card = firstCard(t)
        verify(!a.sheet)
        longPress(card, card.width / 2, card.width / 2)       // on the cover
        verify(a.sheet, "long press opens the sheet")
        verify(keys(a.sheet).indexOf("markFinished") >= 0)
        compare(a.countCalls("openBookPlayer") + a.countCalls("openBook"), 0, "a long press does not also open the book")
        a.closeSheet()
        longPress(card, card.width / 2, card.width + 30)      // on the text
        verify(a.sheet, "long press on the text opens it too")
        a.closeSheet()
        mouseClick(card, card.width / 2, card.width / 2)
        verify(!a.sheet, "a tap opens no sheet")
        compare(a.countCalls("openBookPlayer") + a.countCalls("openBook"), 1)
    }

    function test_home_entries_reflect_state() {
        var t = home(), a = t.host
        var id = a.bid("Moby")
        var h = t.page
        h.openBookSheet(id)
        verify(a.sheet)
        compare(find(a.sheet, "bookEntry-markFinished").text, "Mark as finished")
        verify(find(a.sheet, "bookEntry-download"))
        verify(!find(a.sheet, "bookEntry-read"), "no ebook, no Read")
        a.closeSheet()
        a.library.markFinished(id, true)
        a.downloads.seed([id])
        h.openBookSheet(id)
        compare(find(a.sheet, "bookEntry-markFinished").text, "Mark as not finished")
        verify(find(a.sheet, "bookEntry-remove"), "downloaded: Remove Download")
        verify(!find(a.sheet, "bookEntry-download"))
        a.closeSheet()
        a.library.withEbookIds = [id]
        h.openBookSheet(id)
        verify(find(a.sheet, "bookEntry-read"), "ebook: Read")
        verify(find(a.sheet, "bookEntry-readAlong"))
    }

    function test_home_accessible_element() {
        var t = home()
        var card = firstCard(t)
        var more = find(card, "tileMore")
        verify(more.Accessible.name.indexOf("More actions for") === 0)
        compare(more.Accessible.role, Accessible.Button)
    }

    function test_library_grid_long_press_opens_the_sheet() {
        var a = createTemporaryObject(hostC, null)
        hostRef = a
        a.width = 360; a.height = 800
        waitForRendering(a.contentItem)
        var more = find(a.activePage, "tileMore")
        verify(more, "grid cells carry the accessible element")
        var cell = more.parent
        longPress(cell, cell.width / 2, 40)
        verify(a.sheet, "long press opens the sheet")
        a.closeSheet()
        mouseClick(cell, cell.width / 2, 40)
        verify(!a.sheet)
        compare(a.countCalls("openBookPlayer") + a.countCalls("openBook"), 1)
    }

    function test_desktop_touch_long_press_opens_the_menu() {
        var a = createTemporaryObject(deskC, null)
        verify(a)
        a.navigate("library")
        waitForRendering(a.contentItem)
        var cell = null
        walk(a.contentItem, function (it) { if (!cell && it.visible && it.bookId !== undefined && it.width > 50 && it.height > 80 && it.index === 2) cell = it })
        verify(cell, "grid cell")
        var m = a.view.bookMenu
        verify(!m.visible)
        var tp = touchEvent(cell)
        tp.press(0, cell, 30, 30); tp.commit()
        wait(900)
        tp.release(0, cell, 30, 30); tp.commit()
        tryVerify(function () { return m.opened || m.visible })
        compare(m.book.bookId, cell.bookId)
        m.close()
    }
    // R3S-4: an <img> in a server author/series name used to crash Qt in positionInlineImages when the menu was built.
    function test_markup_in_author_and_series_is_plain_text() {
        var m = createTemporaryObject(menuC, tc)
        verify(m)
        m.book = { bookId: "x", title: "T", author: "Eve <img src='x.png'>", series: "Saga <img src='y.png'> #1", ebookItemId: "" }
        m.popup()
        wait(100)
        var shown = []
        walk(m.contentItem, function (it) { if (it.textFormat !== undefined && /<img/.test(it.text || "")) shown.push(it) })
        verify(shown.length >= 2, "the author and series rows are shown")
        for (var i = 0; i < shown.length; ++i) compare(shown[i].textFormat, Text.PlainText)
        m.close()
    }
}

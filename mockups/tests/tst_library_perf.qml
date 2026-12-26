import QtQuick
import QtTest
import "../../qml/components"
import "../../qml/views"

// R3U-11 / T-7: what a keystroke in the search box costs at 5,000 books, and the contract that lets the real model do the walk.
//
// The mock model has no createView(), so LibraryView keeps its JavaScript filter here: the first test times it (printed, the
// "before"; the C++ side is timed by tests/api/tst_models.cpp viewModelSearchAtFiveThousandBooks, the "after"). The second test checks
// FilteredModel.passAll, the switch LibraryView and the phone's LibraryPage flip when the model is already narrowed by C++: nothing
// walks the predicate, a cleared search costs nothing, and the count follows the model.
TestCase {
    id: tc
    name: "LibraryPerf"
    when: windowShown
    width: 900; height: 600

    ListModel { id: big }
    Component {
        id: viewC
        LibraryView { width: 900; height: 600; library: big; mode: "list" }
    }
    Component {
        id: fmC
        FilteredModel {
            property int calls: 0
            model: src
            predicate: function (m) { calls++; return m.progress > 0 }
            delegate: Item {}
        }
    }
    ListModel { id: src }

    function initTestCase() {
        for (var i = 0; i < 5000; ++i)
            big.append({ bookId: "b" + i, title: "Title " + i + " of the Long Saga", author: "Author " + (i % 400), narrator: "Narrator " + (i % 90),
                         series: "Series " + (i % 300) + " #" + (i % 12), durationSec: 3600 + i, coverUrl: "", progress: (i % 7) / 7,
                         isFinished: i % 11 === 0, addedAt: i, hasEbook: i % 5 === 0, hasAudio: true, ebookProgress: 0 })
    }

    function test_javascript_filter_at_5000_books_is_correct_and_timed() {
        var v = createTemporaryObject(viewC, tc)
        verify(v)
        compare(v.nativeView, null, "the mock model cannot filter in C++")
        tryCompare(v, "shownCount", 5000)
        var typed = ["t", "ti", "tit", "titl", "title", "title 4", "title 49", "title 499"], worst = 0, total = 0
        for (var i = 0; i < typed.length; ++i) {
            var t0 = Date.now()
            v.query = typed[i]
            var dt = Date.now() - t0
            worst = Math.max(worst, dt); total += dt
        }
        compare(v.shownCount, 15, "499, 1499, 2499, 3499, 4499 and 4990..4999")
        var t1 = Date.now()
        v.query = ""
        var clearMs = Date.now() - t1
        compare(v.shownCount, 5000)
        console.info("JS filter, 5000 books: 8 keystrokes worst " + worst + " ms, total " + total + " ms; clearing " + clearMs + " ms")
        verify(total < 60000, "sanity bound only; the real bound is the C++ test")
    }

    function test_pass_all_shows_every_row_without_walking_the_predicate() {
        src.clear()
        src.append({ progress: 0 }); src.append({ progress: 0.5 }); src.append({ progress: 0.2 })
        var fm = createTemporaryObject(fmC, tc)
        compare(fm.shownCount, 2, "the predicate narrows")
        fm.calls = 0
        fm.passAll = true
        compare(fm.shownCount, 3, "passAll: everything the model holds")
        src.append({ progress: 0 })
        compare(fm.shownCount, 4, "the count follows the model")
        wait(50)
        compare(fm.calls, 0, "passAll never walks the predicate")
        fm.passAll = false
        tryCompare(fm, "shownCount", 2)
    }
}

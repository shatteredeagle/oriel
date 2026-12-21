import QtQuick
import QtTest
import "../../qml/components"

// A book marked finished must leave a filtered view (Continue Listening) at once: the model reports it as a dataChanged
// on a role, not as an items change, so FilteredModel has to re-run its predicate on that signal.
TestCase {
    id: tc
    name: "FilteredModel"
    when: windowShown

    ListModel {
        id: src
        ListElement { title: "a"; progress: 0.3; isFinished: false }
        ListElement { title: "b"; progress: 0.5; isFinished: false }
    }
    Component {
        id: fmC
        FilteredModel {
            model: src
            predicate: function (m) { return m.progress > 0 && !m.isFinished }
            delegate: Item {}
        }
    }

    function test_marking_finished_drops_the_row_from_the_view() {
        var fm = createTemporaryObject(fmC, null)
        compare(fm.shownCount, 2)
        src.setProperty(0, "isFinished", true)
        tryCompare(fm, "shownCount", 1)
        src.setProperty(0, "isFinished", false)
        tryCompare(fm, "shownCount", 2)
    }
}

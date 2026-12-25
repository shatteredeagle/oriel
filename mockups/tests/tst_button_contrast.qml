import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/components"

// R3U-5: the phone ships the Basic style, which fills a `highlighted` Button with palette.dark and writes it in
// palette.brightText. PrimaryButton must give those the theme highlight pair; contrast >= 4.5:1 in both schemes.
// run.sh runs this file with QT_QUICK_CONTROLS_STYLE=Basic (the other files run Fusion).
TestCase {
    id: tc
    name: "ButtonContrast"
    when: windowShown
    width: 360; height: 200
    visible: true

    function lum(c) {
        function f(v) { return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
        return 0.2126 * f(c.r) + 0.7152 * f(c.g) + 0.0722 * f(c.b)
    }
    function ratio(a, b) {
        var l1 = lum(a), l2 = lum(b)
        return (Math.max(l1, l2) + 0.05) / (Math.min(l1, l2) + 0.05)
    }
    function over(fg, bg) { return Qt.rgba(fg.r * fg.a + bg.r * (1 - fg.a), fg.g * fg.a + bg.g * (1 - fg.a), fg.b * fg.a + bg.b * (1 - fg.a), 1) }

    Component { id: btnC; Item { property alias b: pb; width: 300; height: 80; PrimaryButton { id: pb; text: "Request access" } } }
    Component { id: plainC; Item { property alias b: pb; width: 300; height: 80; Button { id: pb; text: "Plain"; highlighted: true } } }

    function init() { Theme.isMobile = true }
    function cleanup() { Theme.isMobile = false; Theme.schemeOverride = "system" }

    function test_theme_pairs_have_4p5_contrast() {
        var sets = [Theme.lightTokens, Theme.darkTokens]
        for (var i = 0; i < sets.length; ++i) {
            var t = sets[i]
            verify(ratio(Qt.color(t.highlight), Qt.color(t.highlightedText)) >= 4.5, "highlight/highlightedText")
            verify(ratio(Qt.color(t.window), Qt.color(t.text)) >= 4.5, "window/text")
            verify(ratio(Qt.color(t.base), Qt.color(t.text)) >= 4.5, "base/text")
        }
    }

    function test_primary_button_contrast_per_scheme() {
        var schemes = ["light", "dark"]
        for (var i = 0; i < schemes.length; ++i) {
            Theme.schemeOverride = schemes[i]
            var h = createTemporaryObject(btnC, tc)
            wait(10)
            var bg = over(h.b.background.color, Theme.window)
            var fg = h.b.contentItem.color
            var r = ratio(fg, bg)
            verify(r >= 4.5, schemes[i] + " PrimaryButton contrast " + r.toFixed(2))
            verify(h.b.implicitHeight >= Theme.touchMin, "touch height " + h.b.implicitHeight)
        }
    }

    // documents why the component exists: the stock highlighted button is not readable in the phone palette
    function test_plain_highlighted_button_is_the_problem_under_basic() {
        Theme.schemeOverride = "light"
        var h = createTemporaryObject(plainC, tc)
        h.b.palette.dark = Theme.separator
        h.b.palette.brightText = "white"
        wait(10)
        var r = ratio(h.b.contentItem.color, over(h.b.background.color, Theme.window))
        verify(r < 4.5, "expected the unfixed button to fail, got " + r.toFixed(2))
    }
}

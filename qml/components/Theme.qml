// SPDX-License-Identifier: MIT
pragma Singleton
import QtQuick

// Thin wrapper over SystemPalette so views never hard-code colours.
// Everything is derived from the system palette; light/dark follows the OS.
QtObject {
    id: theme

    readonly property SystemPalette sys: SystemPalette { colorGroup: SystemPalette.Active }

    readonly property color window: useTokens ? tk.window : sys.window
    readonly property color base: useTokens ? tk.base : sys.base
    readonly property color alternateBase: useTokens ? tk.alternateBase : sys.alternateBase
    readonly property color text: useTokens ? tk.text : sys.windowText
    readonly property color highlight: useTokens ? tk.highlight : sys.highlight
    readonly property color highlightedText: useTokens ? tk.highlightedText : sys.highlightedText
    readonly property color secondaryText: Qt.alpha(text, 0.62)
    readonly property color separator: Qt.alpha(text, 0.16)
    readonly property color hover: Qt.alpha(text, 0.07)
    // Sidebar sits one step away from the window colour, like native source lists.
    readonly property color sidebar: Qt.darker(window, 1.04)
    readonly property color coverEdge: Qt.alpha("black", 0.22)
    // The one semantic colour outside the palette: inline error text.
    // light: 5.2:1 on its own 10 % tint over the window colour (the old 0.78/0.18/0.18 gave 4.3:1)
    readonly property color error: isDark ? Qt.lighter(Qt.rgba(0.78, 0.18, 0.18, 1), 1.45) : Qt.rgba(0.70, 0.13, 0.13, 1)
    // The server marker on the progress bar (Scrubber): amber, apart from the highlight of the thumb; 4.5:1 or better on the window colour.
    readonly property color warning: isDark ? "#f2b84b" : "#8f5200"     // amber: a caution that does not block (plain http)
    readonly property color serverMarker: isDark ? "#f2b84b" : "#8f5200"
    readonly property bool isDark: useTokens ? schemeDark : sys.window.hslLightness < 0.5

    // Spacing unit and type scale (relative to the system font).
    readonly property int u: 8
    readonly property real basePt: (Qt.application.font.pointSize > 0 ? Qt.application.font.pointSize : 10) * fontScale
    readonly property real smallPt: basePt * 0.9
    readonly property real titlePt: basePt * 1.45
    readonly property real largePt: basePt * 1.9

    // ------------------------------------------------------------------ mobile (docs/mobile/android-design.md, 2 and 4.8)
    // Desktop never sets any of this, so desktop colours, sizes and fonts are unchanged.
    // Set by MobileWindow (or a test); true by default on the platforms that only ever get the phone shell.
    property bool isMobile: Qt.platform.os === "android" || Qt.platform.os === "ios"

    // System font scale (Settings > Display > Font size). Qt.application.font ignores it on Android (A0 finding),
    // so C++ sets this later from Configuration.fontScale; every text size here is multiplied by it.
    property real fontScale: 1.0
    // Accessibility > Reduce motion (Settings): the app's own animations (page turns, fades, the scrubber's easing) are skipped.
    // AppWindow binds this to the preference; `Theme.ms(180)` is the duration to give an animation.
    property bool reduceMotion: false
    property bool showServerMarker: true    // from Prefs: draw the server marker on the progress bar
    property bool tapToSeek: false          // from Prefs: a click on the progress bar seeks (default: only dragging the handle does)
    function ms(duration) { return reduceMotion ? 0 : duration }

    // Touch tokens, all in dp (Qt Quick units are device independent on Android).
    readonly property int touchMin: 48          // minimum hit area, 8 dp apart (4.8)
    readonly property int gutter: 16
    readonly property int sheetRadius: 16
    readonly property int topBarHeight: 56
    readonly property int tabBarHeight: 64
    readonly property int miniPlayerHeight: 64
    readonly property int railWidth: 80

    // Window width in dp, kept up to date by MobileWindow. 599/600 and 839/840 are the breakpoints.
    property real windowWidth: 360
    readonly property string sizeClass: windowWidth < 600 ? "compact" : windowWidth < 840 ? "medium" : "expanded"
    readonly property bool isCompact: sizeClass === "compact"

    // Safe-area insets (status bar, cutout, gesture bar, keyboard excluded). MobileWindow fills them from Qt's
    // SafeArea attached type; the render harness and tests can set them directly.
    property real safeTop: 0
    // The top inset the page bars (TopBar, Library, title page) apply. The remote-access banner sits above the pages and
    // takes the status-bar inset itself while it shows; the pages then use none (R3U-20d: it was applied twice).
    property bool bannerTakesTopInset: false
    readonly property real contentTop: bannerTakesTopInset ? 0 : safeTop
    property real safeBottom: 0
    property real safeLeft: 0
    property real safeRight: 0

    // Explicit light and dark token sets, used instead of SystemPalette when isMobile (A0: SystemPalette follows
    // light/dark late on Android and gives Material colours). "system" follows Qt.styleHints.colorScheme.
    property string schemeOverride: "system"        // "system" | "light" | "dark"
    readonly property bool useTokens: isMobile
    readonly property bool schemeDark: schemeOverride === "dark" ? true
                                     : schemeOverride === "light" ? false
                                     : Qt.styleHints.colorScheme === Qt.ColorScheme.Dark ? true
                                     : Qt.styleHints.colorScheme === Qt.ColorScheme.Light ? false
                                     : sys.window.hslLightness < 0.5
    readonly property var lightTokens: ({
        window: "#f4f4f6", base: "#ffffff", alternateBase: "#eeeef1", text: "#1b1c1f",
        highlight: "#2a69ad", highlightedText: "#ffffff" })
    readonly property var darkTokens: ({
        window: "#1b1c1f", base: "#131416", alternateBase: "#222326", text: "#ececee",
        highlight: "#6aa6e0", highlightedText: "#0c1722" })
    readonly property var tk: schemeDark ? darkTokens : lightTokens
    // dimmed backdrop behind sheets; plain colour with alpha, no shadow
    readonly property color scrim: Qt.rgba(0, 0, 0, schemeDark ? 0.62 : 0.4)
    // a sheet or the tab bar: one step off the window colour, with a hairline instead of a shadow
    readonly property color surface: useTokens ? (schemeDark ? "#26272b" : "#ffffff") : sys.base
}

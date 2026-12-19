// Renders the mock-data UI to PNGs, offscreen.
//   abp-render <qml-dir> <out-dir> <light|dark> [scene-name ...]
// Env: QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software (set by render.sh).
// Each scene sets properties on the AppWindow (and on its `session`/`player`
// stand-ins), waits for the layout to settle, then saves window->grabWindow().
#include <QDir>
#include <QPalette>
#include <QImage>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStyleHints>
#include <QTimer>
#include <QEventLoop>
#include <QVariantMap>
#include <QDebug>

struct Scene {
    QString name;
    QString scheme;          // "light" | "dark" | "any"
    int w, h;
    QVariantMap win;         // properties on the window
    QVariantMap session;     // properties on window.session
    QVariantMap player;      // properties on window.player
    QStringList calls;       // methods invoked on window.player before the grab
    QString menu;            // argument for window.openMenu(), "" for none
    bool emptyDownloads = false;
};

static void settle(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

static void apply(QObject *o, const QVariantMap &m)
{
    for (auto it = m.begin(); it != m.end(); ++it)
        if (!o->setProperty(it.key().toUtf8(), it.value()))
            qWarning() << "cannot set" << it.key();
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc < 4) { qWarning("usage: abp-render <qml-dir> <out-dir> <light|dark> [scene...]"); return 2; }
    const QString qmlDir = QDir(argv[1]).absolutePath(), outDir = QDir(argv[2]).absolutePath(), scheme = argv[3];
    QStringList only;
    for (int i = 4; i < argc; ++i) only << argv[i];

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) QQuickStyle::setStyle("Fusion");
    // The offscreen platform has no desktop theme, so it ignores the colour scheme.
    // Stand in for a dark OS by setting a plain dark application palette. The QML
    // never sees this: it only reads SystemPalette / the style palette, as it
    // does on a real dark desktop.
    if (scheme == "dark") {
        QPalette p;
        const QColor win("#2b2d30"), base("#1f2023"), text("#e8e8e8"), accent("#3b8fd1");
        p.setColor(QPalette::Window, win);         p.setColor(QPalette::WindowText, text);
        p.setColor(QPalette::Base, base);          p.setColor(QPalette::AlternateBase, QColor("#26282b"));
        p.setColor(QPalette::Text, text);          p.setColor(QPalette::Button, QColor("#3a3c40"));
        p.setColor(QPalette::ButtonText, text);    p.setColor(QPalette::Highlight, accent);
        p.setColor(QPalette::HighlightedText, Qt::white);
        p.setColor(QPalette::ToolTipBase, QColor("#3a3c40")); p.setColor(QPalette::ToolTipText, text);
        p.setColor(QPalette::PlaceholderText, QColor("#8d8f93"));
        p.setColor(QPalette::Light, QColor("#4a4c50")); p.setColor(QPalette::Midlight, QColor("#404246"));
        p.setColor(QPalette::Mid, QColor("#35373a")); p.setColor(QPalette::Dark, QColor("#17181a"));
        p.setColor(QPalette::Shadow, Qt::black);
        p.setColor(QPalette::Link, accent);
        for (auto r : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText })
            p.setColor(QPalette::Disabled, r, QColor("#76787c"));
        QGuiApplication::setPalette(p);
    }

    QQmlApplicationEngine engine;
    engine.load(QUrl::fromLocalFile(qmlDir + "/mock/MockMain.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!win) return 1;
    if (scheme == "dark") {
        // Quick Controls resolve their palette from the window, not from
        // QGuiApplication::setPalette on this platform; copy the dark roles over.
        QObject *wp = win->property("palette").value<QObject *>();
        const QPalette dp = QGuiApplication::palette();
        const QVector<QPair<const char *, QPalette::ColorRole>> roles = {
            {"window", QPalette::Window}, {"windowText", QPalette::WindowText}, {"base", QPalette::Base},
            {"alternateBase", QPalette::AlternateBase}, {"text", QPalette::Text}, {"button", QPalette::Button},
            {"buttonText", QPalette::ButtonText}, {"highlight", QPalette::Highlight},
            {"highlightedText", QPalette::HighlightedText}, {"placeholderText", QPalette::PlaceholderText},
            {"light", QPalette::Light}, {"midlight", QPalette::Midlight}, {"mid", QPalette::Mid},
            {"dark", QPalette::Dark}, {"shadow", QPalette::Shadow}, {"link", QPalette::Link},
            {"toolTipBase", QPalette::ToolTipBase}, {"toolTipText", QPalette::ToolTipText} };
        if (wp) for (const auto &r : roles) wp->setProperty(r.first, dp.color(r.second));
    }
    auto *session = win->property("session").value<QObject *>();
    auto *player = win->property("player").value<QObject *>();

    QList<Scene> scenes = {
        { "library-grid-%1", "any", 1120, 740, { {"page","library"}, {"viewMode","grid"} }, {}, {}, {} },
        { "library-list-%1", "any", 1120, 740, { {"page","library"}, {"viewMode","list"} }, {}, {}, {} },
        { "library-list-sorted-light", "light", 1120, 740, { {"page","library"}, {"viewMode","list"}, {"sortKey",4}, {"sortDescending",true} }, {}, {}, {} },
        { "continue-listening-%1", "any", 1120, 740, { {"page","continue"}, {"viewMode","grid"} }, {}, {}, {} },
        { "authors-%1", "any", 1120, 740, { {"page","authors"} }, {}, {}, {} },
        { "series-%1", "any", 1120, 740, { {"page","series"} }, {}, {}, {} },
        { "series-detail-light", "light", 1120, 740, { {"page","series"} }, {}, {}, {}, "series:Oz" },
        { "search-results-light", "light", 1120, 740, { {"page","library"}, {"viewMode","grid"}, {"searchText","verne"} }, {}, {}, {} },
        { "search-empty-light", "light", 1120, 740, { {"page","library"}, {"viewMode","grid"}, {"searchText","zzzq"} }, {}, {}, {} },
        { "sort-menu-light", "light", 1120, 740, { {"page","library"}, {"viewMode","grid"} }, {}, {}, {}, "sort" },
        { "book-menu-light", "light", 1120, 740, { {"page","library"}, {"viewMode","grid"} }, {}, {}, {}, "book" },
        { "library-switcher-light", "light", 1120, 740, { {"page","library"}, {"viewMode","grid"} }, { {"multiLibrary", true} }, {}, {}, "libraries" },
        { "downloads-%1", "any", 1120, 740, { {"page","downloads"} }, {}, {}, {} },
        { "downloads-empty-light", "light", 1120, 740, { {"page","downloads"} }, {}, {}, {}, "", true },
        { "now-playing-%1", "any", 1120, 740, { {"page","nowplaying"} }, {}, {}, {} },
        { "volume-popup-%1", "any", 1120, 740, { {"page","library"}, {"viewMode","grid"} }, {}, { {"volume", 0.6} }, {}, "volume" },
        { "small-window-volume-%1", "any", 520, 760, { {"page","library"}, {"viewMode","grid"} }, {}, { {"volume", 0.6} }, {}, "volume" },
        { "settings-%1", "any", 1120, 1280, { {"page","settings"} }, {}, {}, {} },
        { "login", "light", 900, 640, { {"page","library"} },
          { {"loggedIn", false}, {"serverUrl", "https://abs.example.com"}, {"username", "reader"},
            {"error", "The server rejected that username or password."} }, {}, {} },
        { "login-dark", "dark", 900, 640, { {"page","library"} },
          { {"loggedIn", false}, {"serverUrl", ""}, {"username", ""}, {"error", ""} }, {}, {} },
        { "login-remote-light", "light", 900, 760, { {"page","library"} },
          { {"loggedIn", false}, {"serverUrl", "https://abs.example.com"}, {"username", "reader"}, {"error", "Remote access token rejected or missing"},
            {"remoteAccessBlocked", true} }, {}, {} },
        { "login-remote-dark", "dark", 900, 760, { {"page","library"} },
          { {"loggedIn", false}, {"serverUrl", "https://abs.example.com"}, {"username", "reader"}, {"error", ""},
            {"remoteAccessConfigured", true}, {"remoteAccessHint", "4e5f"}, {"remoteAccessError", "Enter the Client ID and the Client Secret, or paste id:secret."} }, {}, {} },
        { "settings-remote-light", "light", 1120, 1280, { {"page","settings"} },
          { {"remoteAccessConfigured", true}, {"remoteAccessHint", "4e5f"}, {"remoteAccessBlocked", true} }, {}, {} },
        { "settings-remote-dark", "dark", 1120, 1280, { {"page","settings"} },
          { {"remoteAccessConfigured", false} }, {}, {} },
        { "small-window-narrow", "light", 520, 760, { {"page","library"}, {"viewMode","grid"} }, {}, {}, {} },
        { "small-window-480", "light", 480, 640, { {"page","library"}, {"viewMode","list"} }, {}, {}, {} },
        { "small-window-narrow-dark", "dark", 520, 760, { {"page","nowplaying"} }, {}, {}, {} },
        { "small-window-drawer", "light", 520, 760, { {"page","library"}, {"drawerOpen", true} }, {}, {}, {} },
        { "small-window-downloads", "light", 520, 760, { {"page","downloads"} }, {}, {}, {} },
        { "small-window-settings-dark", "dark", 480, 900, { {"page","settings"} }, {}, {}, {} },
    };

    // restore state the login scenes touch
    const QVariantMap sessionDefault{ {"loggedIn", true}, {"serverUrl", "https://abs.example.com"}, {"username", "reader"}, {"error", ""}, {"multiLibrary", false},
                                      {"remoteAccessConfigured", false}, {"remoteAccessHint", ""}, {"remoteAccessBlocked", false}, {"remoteAccessError", ""} };

    for (Scene s : scenes) {
        if (s.scheme != "any" && s.scheme != scheme) continue;
        s.name.replace("%1", scheme);
        if (!only.isEmpty() && !only.contains(s.name)) continue;
        QMetaObject::invokeMethod(win, "resetDemo");     // downloads, library switcher, sort, filter
        apply(win, { {"page","library"}, {"viewMode","grid"}, {"searchText",""}, {"drawerOpen",false} });
        apply(session, sessionDefault);
        win->resize(s.w, s.h);
        apply(win, s.win);
        if (s.win.contains("sortKey"))      // go through setSort() so the model is really re-ordered
            QMetaObject::invokeMethod(win, "setSort", Q_ARG(QVariant, s.win["sortKey"]), Q_ARG(QVariant, s.win.value("sortDescending", false)));
        apply(session, s.session);
        apply(player, s.player);
        if (s.emptyDownloads) QMetaObject::invokeMethod(win, "emptyDownloads");
        if (s.menu.startsWith("series:"))
            QMetaObject::invokeMethod(win, "showFiltered", Q_ARG(QVariant, "series"), Q_ARG(QVariant, s.menu.mid(7)));
        else if (!s.menu.isEmpty()) { settle(300); QMetaObject::invokeMethod(win, "openMenu", Q_ARG(QVariant, s.menu)); }
        for (const QString &c : s.calls) QMetaObject::invokeMethod(player, c.toUtf8().constData());
        if (s.name.startsWith("now-playing") && scheme == "dark") QMetaObject::invokeMethod(player, "play");
        else QMetaObject::invokeMethod(player, "pause");
        settle(700);
        QImage img = win->grabWindow();
        const QString path = outDir + "/" + s.name + ".png";
        if (!img.save(path)) { qWarning() << "failed to save" << path; return 1; }
        qInfo().noquote() << "wrote" << path << img.size();
    }
    return 0;
}

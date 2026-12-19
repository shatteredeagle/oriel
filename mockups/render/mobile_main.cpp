// Renders the phone Now Playing sheets to PNG, offscreen. Companion of main.cpp (which renders
// the desktop shell); the scenes live in mockups/mobile/NpScene.qml.
//   abp-render-mobile <repo-root> <out-dir> <light|dark>
// Writes mockups/mobile/mobile-<area>-<phone|tablet>-<scheme>.png
#include <QDir>
#include <QPalette>
#include <QImage>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTimer>
#include <QEventLoop>
#include <QDebug>

static void settle(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc < 4) { qWarning("usage: abp-render-mobile <repo-root> <out-dir> <light|dark>"); return 2; }
    const QString root = QDir(argv[1]).absolutePath(), outDir = QDir(argv[2]).absolutePath(), scheme = argv[3];
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) QQuickStyle::setStyle("Fusion");
    QPalette p;
    if (scheme == "dark") {
        const QColor win("#2b2d30"), base("#1f2023"), text("#e8e8e8"), accent("#3b8fd1");
        p.setColor(QPalette::Window, win);         p.setColor(QPalette::WindowText, text);
        p.setColor(QPalette::Base, base);          p.setColor(QPalette::AlternateBase, QColor("#26282b"));
        p.setColor(QPalette::Text, text);          p.setColor(QPalette::Button, QColor("#3a3c40"));
        p.setColor(QPalette::ButtonText, text);    p.setColor(QPalette::Highlight, accent);
        p.setColor(QPalette::HighlightedText, Qt::white);
        p.setColor(QPalette::PlaceholderText, QColor("#8d8f93"));
        p.setColor(QPalette::Light, QColor("#4a4c50")); p.setColor(QPalette::Midlight, QColor("#404246"));
        p.setColor(QPalette::Mid, QColor("#35373a")); p.setColor(QPalette::Dark, QColor("#17181a"));
        QGuiApplication::setPalette(p);
    }
    QQmlEngine engine;
    QQuickWindow win;
    win.setColor(p.color(QPalette::Window));
    QQmlComponent comp(&engine, QUrl::fromLocalFile(root + "/mockups/mobile/NpScene.qml"));
    struct Size { const char *name; int w, h; };
    const Size sizes[] = { {"phone", 360, 800}, {"tablet", 840, 1280} };
    struct Scene { const char *area, *arg; };
    const Scene scenes[] = { {"nowplaying", ""}, {"speed", "speed"}, {"sleep", "sleep"}, {"sleep-active", "sleep-active"},
                             {"chapters", "chapters"}, {"bookmarks", "bookmarks"}, {"nowplaying-snackbar", "snackbar"} };
    for (const Size &sz : sizes) {
        for (const Scene &sc : scenes) {
            QObject *o = comp.create();
            if (!o) { qWarning() << comp.errorString(); return 1; }
            auto *item = qobject_cast<QQuickItem *>(o);
            item->setParentItem(win.contentItem());
            item->setWidth(sz.w); item->setHeight(sz.h);
            win.resize(sz.w, sz.h); win.show();
            if (scheme == "dark") {
                QObject *wp = win.property("palette").value<QObject *>();
                const QVector<QPair<const char *, QPalette::ColorRole>> roles = {
                    {"window", QPalette::Window}, {"windowText", QPalette::WindowText}, {"base", QPalette::Base},
                    {"alternateBase", QPalette::AlternateBase}, {"text", QPalette::Text}, {"button", QPalette::Button},
                    {"buttonText", QPalette::ButtonText}, {"highlight", QPalette::Highlight},
                    {"highlightedText", QPalette::HighlightedText}, {"placeholderText", QPalette::PlaceholderText},
                    {"light", QPalette::Light}, {"midlight", QPalette::Midlight}, {"mid", QPalette::Mid}, {"dark", QPalette::Dark} };
                if (wp) for (const auto &r : roles) wp->setProperty(r.first, p.color(r.second));
            }
            settle(400);
            QMetaObject::invokeMethod(item, "reset");
            if (*sc.arg) QMetaObject::invokeMethod(item, "show", Q_ARG(QVariant, QString(sc.arg)));
            settle(700);
            QImage img = win.grabWindow();
            const QString path = QString("%1/mobile-%2-%3-%4.png").arg(outDir, sc.area, sz.name, scheme);
            if (!img.save(path)) { qWarning() << "failed to save" << path; return 1; }
            qInfo().noquote() << "wrote" << path << img.size();
            delete item;
        }
    }
    return 0;
}

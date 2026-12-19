// Renders scenes of a mobile scene file to PNGs, offscreen.
//   abp-render-mobile <scenes.qml> <out-dir> <light|dark> [prefix-filter ...]
// The QML root is an ApplicationWindow with: property var sceneNames, property var sizes ({name: [w, h]}),
// function reset(), function applyScene(name). Output: <out-dir>/mobile-<scene>-<size>-<scheme>.png
#include <QDir>
#include <QPalette>
#include <QImage>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QEventLoop>
#include <QVariantMap>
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
    if (argc < 4) { qWarning("usage: abp-render-mobile <scenes.qml> <out-dir> <light|dark> [filter...]"); return 2; }
    const QString file = QDir(argv[1]).absolutePath(), outDir = QDir(argv[2]).absolutePath(), scheme = argv[3];
    QStringList only;
    for (int i = 4; i < argc; ++i) only << argv[i];

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) QQuickStyle::setStyle("Fusion");
    if (scheme == "dark") {      // same stand-in for a dark OS as mockups/render/main.cpp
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
    engine.load(QUrl::fromLocalFile(file));
    if (engine.rootObjects().isEmpty()) return 1;
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!win) return 1;
    if (scheme == "dark") {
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
    const QStringList names = win->property("sceneNames").toStringList();
    const QVariantMap sizes = win->property("sizes").toMap();
    for (auto it = sizes.begin(); it != sizes.end(); ++it) {
        const QVariantList wh = it.value().toList();
        for (const QString &name : names) {
            const QString out = QString("mobile-%1-%2-%3").arg(name, it.key(), scheme);
            if (!only.isEmpty()) {
                bool hit = false;
                for (const QString &f : only) hit = hit || out.contains(f);
                if (!hit) continue;
            }
            win->resize(wh[0].toInt(), wh[1].toInt());
            QMetaObject::invokeMethod(win, "reset");
            settle(100);
            QMetaObject::invokeMethod(win, "applyScene", Q_ARG(QVariant, name));
            settle(600);
            const QImage img = win->grabWindow();
            const QString path = outDir + "/" + out + ".png";
            if (!img.save(path)) { qWarning() << "failed to save" << path; return 1; }
            qInfo().noquote() << "wrote" << path << img.size();
        }
    }
    return 0;
}

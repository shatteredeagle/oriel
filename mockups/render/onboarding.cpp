// Renders the sign-in onboarding sketch (mockups/onboarding/OnboardingScene.qml) to PNG, offscreen.
//   abp-render-onboarding <repo-root> <out-dir> <light|dark>
// Writes <out-dir>/onboarding-<scene>-<phone|tablet>-<scheme>.png
#include <QDir>
#include <QPalette>
#include <QImage>
#include <QGuiApplication>
#include <QQmlEngine>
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
    if (argc < 4) { qWarning("usage: abp-render-onboarding <repo-root> <out-dir> <light|dark>"); return 2; }
    const QString root = QDir(argv[1]).absolutePath(), outDir = QDir(argv[2]).absolutePath(), scheme = argv[3];
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) QQuickStyle::setStyle("Basic");   // the phone ships Basic
    QPalette p;
    if (scheme == "dark") {
        p.setColor(QPalette::Window, QColor("#1b1c1f"));  p.setColor(QPalette::WindowText, QColor("#ececee"));
        p.setColor(QPalette::Base, QColor("#131416"));    p.setColor(QPalette::AlternateBase, QColor("#222326"));
        p.setColor(QPalette::Text, QColor("#ececee"));    p.setColor(QPalette::Button, QColor("#2c2d31"));
        p.setColor(QPalette::ButtonText, QColor("#ececee")); p.setColor(QPalette::Highlight, QColor("#6aa6e0"));
        p.setColor(QPalette::HighlightedText, QColor("#0c1722")); p.setColor(QPalette::PlaceholderText, QColor("#8d8f93"));
        p.setColor(QPalette::Light, QColor("#4a4c50")); p.setColor(QPalette::Midlight, QColor("#404246"));
        p.setColor(QPalette::Mid, QColor("#35373a")); p.setColor(QPalette::Dark, QColor("#17181a"));
        QGuiApplication::setPalette(p);
    }
    QQmlEngine engine;
    QQuickWindow win;
    win.setColor(scheme == "dark" ? QColor("#1b1c1f") : QColor("#f4f4f6"));
    QQmlComponent comp(&engine, QUrl::fromLocalFile(root + "/mockups/onboarding/OnboardingScene.qml"));
    struct Size { const char *name; int w, h; bool all; };
    const Size sizes[] = { {"phone", 360, 800, true}, {"tablet", 840, 1280, false} };
    const char *scenes[] = { "s1-empty", "s1-checking", "s1-error", "s1-http", "s2-waiting", "s2-approved", "s2-denied",
                             "s2-expired", "s2-direct", "s3-empty", "s3-error" };
    const QSet<QString> tabletScenes = { "s1-empty", "s2-waiting", "s3-error" };
    for (const Size &sz : sizes) {
        for (const char *sc : scenes) {
            if (!sz.all && !tabletScenes.contains(sc)) continue;
            QObject *o = comp.create();
            if (!o) { qWarning() << comp.errorString(); return 1; }
            auto *item = qobject_cast<QQuickItem *>(o);
            item->setProperty("scheme", scheme);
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
            settle(300);
            QMetaObject::invokeMethod(item, "show", Q_ARG(QVariant, QString(sc)));
            settle(500);
            QImage img = win.grabWindow();
            const QString path = QString("%1/onboarding-%2-%3-%4.png").arg(outDir, sc, sz.name, scheme);
            if (!img.save(path)) { qWarning() << "failed to save" << path; return 1; }
            qInfo().noquote() << "wrote" << path << img.size();
            delete item;
        }
    }
    return 0;
}

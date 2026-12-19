// Renders the phone shell (qml/mock/MockMobileMain.qml) to PNGs, offscreen. Scenes are data, in JSON, so the three
// A4 agents add theirs as files and never touch this program:
//   abp-render-mobile <qml-dir> <scenes-dir> <out-dir> <light|dark> [scene-name ...]
// A scene file holds {"scenes": [ ... ]}; a scene is
//   { "name": "mobile-home-%2-%1",           // %1 = light|dark, %2 = size label
//     "sizes": [["phone",360,800], ["tablet",840,1280]],        // optional, default phone + tablet
//     "only": "phone",                       // optional: render only this size label
//     "insets": [24,0,0,16],                 // optional top,bottom,left,right in dp (a status bar and a gesture bar)
//     "fontScale": 1.3,                      // optional
//     "settle": 700,                         // optional ms before the grab
//     "steps": [ {"on":"win", "set":{"tabIndex":1}}, {"on":"win","call":"openBook","args":["abc"]}, {"wait":300} ] }
// "on" is win (default) or the name of a window property holding an object (player, session, downloads, library, reader).
// The colour scheme is forced through MobileWindow.colorScheme, so the explicit light/dark token sets are what is shown.
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QEventLoop>
#include <QDebug>

static void settle(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

static void call(QObject *o, const QString &fn, const QVariantList &a)
{
    const QByteArray name = fn.toUtf8();
    bool ok = false;
    switch (a.size()) {
    case 0: ok = QMetaObject::invokeMethod(o, name.constData()); break;
    case 1: ok = QMetaObject::invokeMethod(o, name.constData(), Q_ARG(QVariant, a[0])); break;
    case 2: ok = QMetaObject::invokeMethod(o, name.constData(), Q_ARG(QVariant, a[0]), Q_ARG(QVariant, a[1])); break;
    case 3: ok = QMetaObject::invokeMethod(o, name.constData(), Q_ARG(QVariant, a[0]), Q_ARG(QVariant, a[1]), Q_ARG(QVariant, a[2])); break;
    default: break;
    }
    if (!ok) qWarning().noquote() << "cannot call" << fn << "with" << a.size() << "arguments";
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc < 5) { qWarning("usage: abp-render-mobile <qml-dir> <scenes-dir> <out-dir> <light|dark> [scene...]"); return 2; }
    const QString qmlDir = QDir(argv[1]).absolutePath(), scenesDir = QDir(argv[2]).absolutePath(),
                  outDir = QDir(argv[3]).absolutePath(), scheme = argv[4];
    QStringList only;
    for (int i = 5; i < argc; ++i) only << argv[i];
    QDir().mkpath(outDir);

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) QQuickStyle::setStyle("Fusion");
    QQmlApplicationEngine engine;
    engine.load(QUrl::fromLocalFile(qmlDir + "/mock/MockMobileMain.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!win) return 1;
    win->setProperty("colorScheme", scheme);

    QJsonArray scenes;
    for (const QFileInfo &fi : QDir(scenesDir).entryInfoList({ "*.json" }, QDir::Files, QDir::Name)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError err;
        const auto doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (err.error != QJsonParseError::NoError) { qWarning().noquote() << fi.fileName() << err.errorString(); return 1; }
        for (const auto &v : doc.object().value("scenes").toArray()) scenes.append(v);
    }
    const QJsonArray defaultSizes{ QJsonArray{ "phone", 360, 800 }, QJsonArray{ "tablet", 840, 1280 } };

    for (const auto &sv : scenes) {
        const QJsonObject s = sv.toObject();
        const QString sch = s.value("scheme").toString("any");
        if (sch != "any" && sch != scheme) continue;
        for (const auto &zv : s.contains("sizes") ? s.value("sizes").toArray() : defaultSizes) {
            const QJsonArray z = zv.toArray();
            const QString label = z[0].toString();
            if (s.contains("only") && s.value("only").toString() != label) continue;
            QString name = s.value("name").toString();
            name.replace("%1", scheme).replace("%2", label);
            if (!only.isEmpty() && !only.contains(name)) continue;

            QMetaObject::invokeMethod(win, "resetDemo");
            win->setProperty("insetsOverride", QVariant());
            win->setProperty("fontScale", 1.0);
            win->resize(z[1].toInt(), z[2].toInt());
            if (s.contains("insets")) {
                const auto in = s.value("insets").toArray();
                win->setProperty("insetsOverride", QVariantMap{ {"top", in[0].toDouble()}, {"bottom", in[1].toDouble()},
                                                                {"left", in[2].toDouble()}, {"right", in[3].toDouble()} });
            }
            if (s.contains("fontScale")) win->setProperty("fontScale", s.value("fontScale").toDouble());
            settle(150);
            for (const auto &stv : s.value("steps").toArray()) {
                const QJsonObject st = stv.toObject();
                if (st.contains("wait")) { settle(st.value("wait").toInt()); continue; }
                const QString on = st.value("on").toString("win");
                QObject *target = on == "win" ? static_cast<QObject *>(win) : win->property(on.toUtf8()).value<QObject *>();
                if (!target) { qWarning().noquote() << name << ": no object" << on; continue; }
                const auto set = st.value("set").toObject();
                for (auto it = set.begin(); it != set.end(); ++it)
                    if (!target->setProperty(it.key().toUtf8(), it.value().toVariant())) qWarning().noquote() << "cannot set" << it.key();
                if (st.contains("call")) call(target, st.value("call").toString(), st.value("args").toArray().toVariantList());
            }
            QMetaObject::invokeMethod(win->property("player").value<QObject *>(), "pause");
            settle(s.value("settle").toInt(700));
            const QImage img = win->grabWindow();
            const QString path = outDir + "/" + name + ".png";
            if (!img.save(path)) { qWarning() << "failed to save" << path; return 1; }
            qInfo().noquote() << "wrote" << path << img.size();
        }
    }
    return 0;
}

// SPDX-License-Identifier: MIT
#include "core_process.h"
#include "api/request_gate.h"
#include "core_server.h"
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <csignal>

namespace abp::remote {

QString socketNameFromEnv()
{
    const QString e = qEnvironmentVariable("ABP_REMOTE_SOCKET");
    return e.isEmpty() ? defaultSocketName() : e;
}

int runCoreProcess(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    abp::installRedactingLogHandler();
    QCoreApplication::setApplicationName("oriel");
    QCoreApplication::setOrganizationName("oriel");
    qRegisterMetaType<abp::PlaybackSession>();
    CoreOptions o;
    o.writerMode = CoreOptions::WriterMode::Enforce;
    OrielCore core(o);
    if (!core.isWriter()) {
        qCritical("oriel --core: another core owns this data directory");
        return 2;
    }
    CoreServer server(&core);
    if (!server.listen(socketNameFromEnv())) {
        qCritical("oriel --core: cannot listen: %s", qPrintable(server.errorString()));
        return 2;
    }
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &core, &OrielCore::shutdown);
    core.session()->restore();
    qInfo("oriel core listening on %s", qPrintable(server.serverName()));
    auto quit = [](int) { QCoreApplication::quit(); };
    std::signal(SIGINT, quit);
    std::signal(SIGTERM, quit);
    return app.exec();
}

} // namespace abp::remote

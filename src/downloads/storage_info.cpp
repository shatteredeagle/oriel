// SPDX-License-Identifier: MIT
#include "storage_info.h"
#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#if defined(Q_OS_UNIX)
#include <sys/statvfs.h>
#endif

namespace abp {

StorageBytes storageBytes(const QString &path)
{
    StorageBytes r;
    // The folder may not exist yet: ask the nearest existing parent.
    QString p = QDir::cleanPath(path);
    while (!p.isEmpty() && !QFileInfo::exists(p)) {
        const QString up = QFileInfo(p).absolutePath();
        if (up == p) break;
        p = up;
    }
    if (p.isEmpty()) return r;
#if defined(Q_OS_UNIX)
    struct statvfs sv;
    if (::statvfs(QFile::encodeName(p).constData(), &sv) == 0) {
        r.free = qint64(sv.f_bavail) * qint64(sv.f_frsize);
        r.total = qint64(sv.f_blocks) * qint64(sv.f_frsize);
        return r;
    }
#endif
    const QStorageInfo si(p);
    if (si.isValid()) { r.free = si.bytesAvailable(); r.total = si.bytesTotal(); }
    return r;
}

} // namespace abp

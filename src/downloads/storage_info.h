// SPDX-License-Identifier: MIT
// Free and total bytes of the volume a path lives on. statvfs on every unix (Android included: QStorageInfo walks the mount
// table, which Android's app sandbox does not always expose), QStorageInfo elsewhere. Both -1 when unknown.
#pragma once
#include <QString>

namespace abp {

struct StorageBytes {
    qint64 free = -1;     // available to this app (f_bavail)
    qint64 total = -1;
};

StorageBytes storageBytes(const QString &path);

} // namespace abp

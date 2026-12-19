// SPDX-License-Identifier: MIT
// QML's own network manager (Image, AnimatedImage and every other `source: "https://..."`) must be a GatedNam too, or covers
// would reach a Cloudflare Access gateway without the service token (docs/remote-access.md).
#pragma once
#include "api/request_gate.h"
#include <QQmlNetworkAccessManagerFactory>

namespace abp {

class GatedNamFactory : public QQmlNetworkAccessManagerFactory {
public:
    QNetworkAccessManager *create(QObject *parent) override { return makeNam(parent); }
};

} // namespace abp

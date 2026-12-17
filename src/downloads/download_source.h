// SPDX-License-Identifier: MIT
// What the download manager needs from the server. Kept tiny and abstract so src/downloads has no
// dependency on AbsClient: the integrator wires an implementation (AbsItemSource below, or an adapter
// around AbsClient). Nothing here is ever persisted with a token in it.
#pragma once
#include "api/types.h"
#include <QNetworkRequest>
#include <QObject>
#include <QUrl>
#include <QVector>

namespace abp {

struct PlanTrack {
    AudioTrack track;       // index, startOffsetSec, durationSec, mime, url (auth-free; see authorize())
    qint64 sizeBytes = 0;   // size the server reports for the file; 0 = unknown (no integrity check)
    QString fileName;       // original file name, only its extension is used locally
};

struct DownloadPlan {
    QString bookId;
    QString title, author, narrator;
    QUrl coverUrl;          // auth-free; may be empty
    QVector<PlanTrack> tracks;
};

class IDownloadSource : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // Async. Answers with planReady or planFailed for the same bookId.
    virtual void requestPlan(const QString &bookId) = 0;
    // Adds authentication (an Authorization header) to a request. Called for every transfer.
    virtual void authorize(QNetworkRequest &req) const = 0;
signals:
    void planReady(const abp::DownloadPlan &plan);
    void planFailed(const QString &bookId, const QString &error);
};

} // namespace abp
Q_DECLARE_METATYPE(abp::DownloadPlan)

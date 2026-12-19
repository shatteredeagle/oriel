// SPDX-License-Identifier: MIT
// IDownloadSource backed by GET /api/items/{id}?expanded=1 and the per-file endpoint
// /api/items/{id}/file/{ino}. Auth is a Bearer header, so no URL ever contains the token.
// Standalone on purpose (own server URL + token setters); the integrator feeds it from Session/AbsClient.
#pragma once
#include "download_source.h"
#include <QNetworkAccessManager>

namespace abp {

class AbsItemSource : public IDownloadSource {
    Q_OBJECT
public:
    explicit AbsItemSource(QNetworkAccessManager *nam, QObject *parent = nullptr);
    void setServerUrl(const QUrl &url) { m_base = url; }      // "http(s)://host[:port][/prefix]"
    void setToken(const QString &token) { const bool was = ready(); m_token = token; if (ready() != was) emit readyChanged(); } // memory only
    void setExtraHeaders(const QList<QPair<QByteArray, QByteArray>> &h) { m_extra = h; }   // a gateway in front of the server (applied to every request)
    bool ready() const override { return !m_token.isEmpty(); }
    void requestPlan(const QString &bookId) override;
    void authorize(QNetworkRequest &req) const override;

    static DownloadPlan parseEbookItem(const QJsonObject &item, const QUrl &base, QString *error);   // plan keyed ebookKey(id)
    static DownloadPlan parseItem(const QJsonObject &item, const QUrl &base, QString *error);

private:
    QNetworkAccessManager *m_nam;
    QUrl m_base;
    QString m_token;
    QList<QPair<QByteArray, QByteArray>> m_extra;
};

} // namespace abp

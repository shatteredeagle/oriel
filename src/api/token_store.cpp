// SPDX-License-Identifier: MIT
#include "token_store.h"
#ifndef ABP_NO_KEYCHAIN
#include <qt6keychain/keychain.h>
#else
#include <QHash>
#endif

namespace abp {

#ifndef ABP_NO_KEYCHAIN
KeychainTokenStore::KeychainTokenStore(QObject *parent, QString service) : QObject(parent), m_service(std::move(service)) {}

void KeychainTokenStore::read(const QString &account, std::function<void(const QString &, const QString &)> cb)
{
    auto *job = new QKeychain::ReadPasswordJob(m_service, this);
    job->setKey(account);
    connect(job, &QKeychain::Job::finished, this, [job, cb]() {
        if (job->error() == QKeychain::EntryNotFound)
            cb({}, {});
        else if (job->error() != QKeychain::NoError)
            cb({}, job->errorString());
        else
            cb(job->textData(), {});
        job->deleteLater();
    });
    job->start();
}

void KeychainTokenStore::write(const QString &account, const QString &token, std::function<void(const QString &)> cb)
{
    auto *job = new QKeychain::WritePasswordJob(m_service, this);
    job->setKey(account);
    job->setTextData(token);
    connect(job, &QKeychain::Job::finished, this, [job, cb]() {
        cb(job->error() == QKeychain::NoError ? QString() : job->errorString());
        job->deleteLater();
    });
    job->start();
}

void KeychainTokenStore::remove(const QString &account, std::function<void(const QString &)> cb)
{
    auto *job = new QKeychain::DeletePasswordJob(m_service, this);
    job->setKey(account);
    connect(job, &QKeychain::Job::finished, this, [job, cb]() {
        cb(job->error() == QKeychain::NoError || job->error() == QKeychain::EntryNotFound ? QString() : job->errorString());
        job->deleteLater();
    });
    job->start();
}

#else
// Android A0 stand-in: tokens live in memory for this run only (no QtKeychain on Android). The real store is
// AndroidTokenStore over the Keystore (docs/mobile/android-design.md section 7).
static QHash<QString, QString> &memStore() { static QHash<QString, QString> h; return h; }
KeychainTokenStore::KeychainTokenStore(QObject *parent, QString service) : QObject(parent), m_service(std::move(service)) {}
void KeychainTokenStore::read(const QString &a, std::function<void(const QString &, const QString &)> cb) { cb(memStore().value(a), {}); }
void KeychainTokenStore::write(const QString &a, const QString &t, std::function<void(const QString &)> cb) { memStore().insert(a, t); cb({}); }
void KeychainTokenStore::remove(const QString &a, std::function<void(const QString &)> cb) { memStore().remove(a); cb({}); }
#endif

} // namespace abp

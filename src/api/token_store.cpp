// SPDX-License-Identifier: MIT
#include "token_store.h"
#include <qt6keychain/keychain.h>

namespace abp {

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

} // namespace abp

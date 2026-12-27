// SPDX-License-Identifier: MIT
// One OS keychain item for everything Oriel stores on desktop. Each separate keychain item is its own access-control entry, and on
// macOS an ad-hoc signed app gets a password prompt per item after every update (the code identity changes). VaultStore keeps all
// secrets in ONE item (service "oriel", key "vault", a JSON blob), reads it once per launch into memory, and migrates the older
// one-item-per-secret layout lazily, per account, without ever deleting an old item before the new blob is safely written.
// Pure Qt Core: the keychain itself sits behind IKeychainBackend (QtKeychain in production, an in-memory fake in tests).
#pragma once
#include "token_store.h"
#include <QHash>
#include <QSet>
#include <QString>
#include <deque>
#include <functional>

namespace abp {

class IKeychainBackend {
public:
    virtual ~IKeychainBackend() = default;
    // found=false with an empty error is "no such entry"; a non-empty error means the store could not be read (locked, refused).
    virtual void read(const QString &service, const QString &key, std::function<void(const QString &value, bool found, const QString &error)> cb) = 0;
    virtual void write(const QString &service, const QString &key, const QString &value, std::function<void(const QString &error)> cb) = 0;
    // A missing entry is not an error.
    virtual void remove(const QString &service, const QString &key, std::function<void(const QString &error)> cb) = 0;
};

class VaultStore : public QObject, public ITokenStore {
    Q_OBJECT
public:
    // `backend` is borrowed and must outlive the store. Operations run strictly one at a time, in call order.
    explicit VaultStore(IKeychainBackend *backend, QObject *parent = nullptr, QString service = QStringLiteral("oriel"),
                        QString vaultKey = QStringLiteral("vault"));
    void read(const QString &account, std::function<void(const QString &, const QString &)> cb) override;
    void write(const QString &account, const QString &token, std::function<void(const QString &)> cb) override;
    void remove(const QString &account, std::function<void(const QString &)> cb) override;

private:
    using Done = std::function<void()>;
    void enqueue(std::function<void(Done)> op);
    void pump();
    void ensureLoaded(std::function<void(const QString &error)> then);
    void persist(std::function<void(const QString &error)> then);   // writes the whole blob
    // Deletes the old stand-alone item of `account`. Until it is gone the account stays in m_pending (persisted in the blob), and every
    // later read, write and remove retries it first. then(error) is empty once the item is gone.
    void deleteLegacy(const QString &account, std::function<void(const QString &error)> then);
    void retryPending(QStringList accounts, std::function<void()> then);
    QString serialize() const;
    bool parse(const QString &text);

    IKeychainBackend *m_backend;
    QString m_service, m_vaultKey;
    bool m_loaded = false;
    QHash<QString, QString> m_items;   // account -> secret
    QSet<QString> m_checked;           // accounts whose old stand-alone item was already migrated or found absent
    QSet<QString> m_pending;           // accounts whose old stand-alone item must still be deleted (a delete failed)
    std::deque<std::function<void(Done)>> m_queue;
    bool m_busy = false;
};

} // namespace abp

// SPDX-License-Identifier: MIT
#include "vault_store.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace abp {

VaultStore::VaultStore(IKeychainBackend *backend, QObject *parent, QString service, QString vaultKey)
    : QObject(parent), m_backend(backend), m_service(std::move(service)), m_vaultKey(std::move(vaultKey)) {}

void VaultStore::enqueue(std::function<void(Done)> op)
{
    m_queue.push_back(std::move(op));
    pump();
}

void VaultStore::pump()
{
    if (m_busy || m_queue.empty()) return;
    m_busy = true;
    auto op = std::move(m_queue.front());
    m_queue.pop_front();
    op([this] { m_busy = false; pump(); });
}

QString VaultStore::serialize() const
{
    QJsonObject items;
    for (auto it = m_items.cbegin(); it != m_items.cend(); ++it) items.insert(it.key(), it.value());
    QStringList checked(m_checked.cbegin(), m_checked.cend());
    checked.sort();
    QStringList pending(m_pending.cbegin(), m_pending.cend());
    pending.sort();
    QJsonObject o{{"v", 1}, {"items", items}, {"checked", QJsonArray::fromStringList(checked)}, {"pending_delete", QJsonArray::fromStringList(pending)}};
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

// Strict: every item value and every list member must be a string, or the whole blob is rejected (and left untouched in the keychain).
bool VaultStore::parse(const QString &text)
{
    QJsonParseError pe;
    const QJsonDocument d = QJsonDocument::fromJson(text.toUtf8(), &pe);
    if (pe.error != QJsonParseError::NoError || !d.isObject()) return false;
    const QJsonObject o = d.object();
    if (o.value("v").toInt() != 1 || !o.value("items").isObject()) return false;
    QHash<QString, QString> items;
    const QJsonObject jitems = o.value("items").toObject();
    for (auto it = jitems.begin(); it != jitems.end(); ++it) {
        if (!it.value().isString()) return false;
        items.insert(it.key(), it.value().toString());
    }
    auto strings = [&o](const char *key, QSet<QString> &out, bool &ok) {
        const QJsonValue v = o.value(QLatin1String(key));
        if (v.isUndefined()) return;   // absent is fine
        if (!v.isArray()) { ok = false; return; }
        for (const QJsonValue &m : v.toArray()) {
            if (!m.isString()) { ok = false; return; }
            out.insert(m.toString());
        }
    };
    QSet<QString> checked, pending;
    bool ok = true;
    strings("checked", checked, ok);
    strings("pending_delete", pending, ok);
    if (!ok) return false;
    m_items = items;
    m_checked = checked;
    m_pending = pending;
    return true;
}

// Reads the vault item once per process. A missing item is an empty vault (nothing is written until the first change);
// an unreadable or unparseable one is an ERROR and is never overwritten, so a locked keychain cannot lose the secrets.
void VaultStore::ensureLoaded(std::function<void(const QString &)> then)
{
    if (m_loaded) return then({});
    m_backend->read(m_service, m_vaultKey, [this, then](const QString &value, bool found, const QString &error) {
        if (!error.isEmpty()) return then(error);
        if (found) {
            if (!parse(value)) return then(QStringLiteral("the stored vault could not be read"));
        } else {
            m_items.clear();
            m_checked.clear();
            m_pending.clear();
        }
        m_loaded = true;
        then({});
    });
}

void VaultStore::persist(std::function<void(const QString &)> then)
{
    m_backend->write(m_service, m_vaultKey, serialize(), std::move(then));
}

void VaultStore::deleteLegacy(const QString &account, std::function<void(const QString &)> then)
{
    m_backend->remove(m_service, account, [this, account, then](const QString &e) {
        if (!e.isEmpty()) return then(e);   // stays pending: retried by the next operation and the next launch
        if (!m_pending.remove(account)) return then({});
        persist([then](const QString &) { then({}); });   // best effort: if it fails, the next launch repeats a delete of a missing item, which is fine
    });
}

void VaultStore::retryPending(QStringList accounts, std::function<void()> then)
{
    if (accounts.isEmpty()) return then();
    const QString a = accounts.takeFirst();
    deleteLegacy(a, [this, accounts, then](const QString &) { retryPending(accounts, then); });
}

// Every operation: load the vault, retry any old-item deletes that failed earlier, then run.
void VaultStore::read(const QString &account, std::function<void(const QString &, const QString &)> cb)
{
    enqueue([this, account, cb](Done done) {
        ensureLoaded([this, account, cb, done](const QString &err) {
            if (!err.isEmpty()) { cb({}, err); return done(); }
            retryPending(QStringList(m_pending.cbegin(), m_pending.cend()), [this, account, cb, done]() {
                if (m_items.contains(account) || m_checked.contains(account)) {
                    cb(m_items.value(account), {});
                    return done();
                }
                // First sight of this account since the single-item layout: look for the old stand-alone item.
                m_backend->read(m_service, account, [this, account, cb, done](const QString &old, bool found, const QString &rerr) {
                    if (!rerr.isEmpty()) { cb({}, rerr); return done(); }   // could not look: an error, retried next time
                    if (!found) {
                        m_checked.insert(account);   // in memory only; it reaches the keychain with the next write, so a miss costs no extra write
                        cb({}, {});
                        return done();
                    }
                    m_items.insert(account, old);
                    m_checked.insert(account);
                    m_pending.insert(account);   // persisted together with the value: if the delete below fails it is retried
                    persist([this, account, old, cb, done](const QString &werr) {
                        if (!werr.isEmpty()) {
                            // Not safely stored: keep the old item, forget the migration, still hand the value to the caller.
                            m_items.remove(account);
                            m_checked.remove(account);
                            m_pending.remove(account);
                            cb(old, {});
                            return done();
                        }
                        deleteLegacy(account, [cb, old, done](const QString &) { cb(old, {}); done(); });   // a failed delete only leaves a stale copy, retried later
                    });
                });
            });
        });
    });
}

void VaultStore::write(const QString &account, const QString &token, std::function<void(const QString &)> cb)
{
    enqueue([this, account, token, cb](Done done) {
        ensureLoaded([this, account, token, cb, done](const QString &err) {
            if (!err.isEmpty()) { cb(err); return done(); }
            retryPending(QStringList(m_pending.cbegin(), m_pending.cend()), [this, account, token, cb, done]() {
                const bool had = m_items.contains(account);
                const QString prev = m_items.value(account);
                const bool wasChecked = m_checked.contains(account);
                if (had && prev == token && wasChecked) { cb({}); return done(); }   // nothing to store
                m_items.insert(account, token);
                m_checked.insert(account);
                const bool addPending = !wasChecked;
                if (addPending) m_pending.insert(account);   // the old stand-alone item (if any) is stale once the vault holds this value
                persist([this, account, had, prev, wasChecked, addPending, cb, done](const QString &werr) {
                    if (!werr.isEmpty()) {
                        if (had) m_items.insert(account, prev); else m_items.remove(account);
                        if (!wasChecked) m_checked.remove(account);
                        if (addPending) m_pending.remove(account);
                        cb(werr);
                        return done();
                    }
                    if (!addPending) { cb({}); return done(); }
                    deleteLegacy(account, [cb, done](const QString &) { cb({}); done(); });
                });
            });
        });
    });
}

void VaultStore::remove(const QString &account, std::function<void(const QString &)> cb)
{
    enqueue([this, account, cb](Done done) {
        ensureLoaded([this, account, cb, done](const QString &err) {
            if (!err.isEmpty()) { cb(err); return done(); }
            retryPending(QStringList(m_pending.cbegin(), m_pending.cend()), [this, account, cb, done]() {
                const bool had = m_items.contains(account);
                const bool wasChecked = m_checked.contains(account);
                // Already gone from the vault: removal succeeded only if no old item of it is still waiting to be deleted.
                if (!had && wasChecked) {
                    cb(m_pending.contains(account) ? QStringLiteral("the old stored copy could not be deleted") : QString());
                    return done();
                }
                const QString prev = m_items.value(account);
                m_items.remove(account);
                m_checked.insert(account);   // the old stand-alone item is deleted below, so it must not come back through a later read
                const bool addPending = !wasChecked;
                if (addPending) m_pending.insert(account);
                persist([this, account, had, prev, wasChecked, addPending, cb, done](const QString &werr) {
                    if (!werr.isEmpty()) {
                        if (had) m_items.insert(account, prev);
                        if (!wasChecked) m_checked.remove(account);
                        if (addPending) m_pending.remove(account);
                        cb(werr);
                        return done();
                    }
                    if (!addPending) { cb({}); return done(); }
                    deleteLegacy(account, [cb, done](const QString &e) { cb(e); done(); });
                });
            });
        });
    });
}

} // namespace abp

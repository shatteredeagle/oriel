// SPDX-License-Identifier: MIT
#include "reader_controller.h"
#include <QThreadPool>
#include <QAbstractTextDocumentLayout>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QHostAddress>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QPainter>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextLayout>
#include <QTimer>
#include <climits>

namespace abp {
namespace {
constexpr int kLastPage = -2;
constexpr qint64 kManifestTtlMs = 10 * 60 * 1000;
const char *kAccountPrefix = "bookbridge:";

struct Colors { QColor page, text, mark, user, find, findCur, sel; };
Colors colorsFor(const QString &theme, bool systemDark)
{
    const QString t = theme == QLatin1String("auto") ? (systemDark ? QStringLiteral("dark") : QStringLiteral("light")) : theme;
    if (t == QLatin1String("dark")) return {QColor("#1d1e20"), QColor("#d9d9d6"), QColor("#5b5120"), QColor("#3f5f3a"), QColor("#4d4a2c"), QColor("#9a7b1c"), QColor("#2f5d8c")};
    if (t == QLatin1String("sepia")) return {QColor("#f3ead7"), QColor("#4a3b2a"), QColor("#e6cf86"), QColor("#b8d8a0"), QColor("#ecdca0"), QColor("#e8a951"), QColor("#9cc3e6")};
    return {QColor("#fdfdfc"), QColor("#1c1c1c"), QColor("#ffe98a"), QColor("#bfe8b0"), QColor("#fff0a8"), QColor("#ffb347"), QColor("#a8cdf2")};
}
} // namespace

ReaderController::ReaderController(QObject *parent) : ReaderController(Options(), parent) {}

ReaderController::ReaderController(const Options &o, QObject *parent) : QObject(parent)
{
    m_settings = o.settings ? o.settings : new QSettings(this);
    m_store = o.tokenStore ? o.tokenStore : new KeychainTokenStore(this);
    m_client = new BookBridgeClient(this, o.nam);
    m_client->setCacheDir(o.cacheDir.isEmpty() ? QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath(QStringLiteral("reader")) : o.cacheDir);
    m_conv = new PositionConverter(this, o.nam);
    m_conv->client()->setCacheDir(m_client->cacheDir());
    connect(m_conv, &PositionConverter::converted, this, &ReaderController::positionConverted);
    m_fontPt = qBound(8.0, m_settings->value(QStringLiteral("reader/fontPt"), 13.0).toDouble(), 40.0);
    m_family = m_settings->value(QStringLiteral("reader/family"), QStringLiteral("serif")).toString() == QLatin1String("sans") ? QStringLiteral("sans") : QStringLiteral("serif");
    const QString th = m_settings->value(QStringLiteral("reader/theme"), QStringLiteral("auto")).toString();
    m_theme = (th == QLatin1String("light") || th == QLatin1String("dark") || th == QLatin1String("sepia")) ? th : QStringLiteral("auto");
    m_highlight = m_settings->value(QStringLiteral("reader/highlight"), true).toBool();
    m_lineHeight = qBound(110, m_settings->value(QStringLiteral("reader/lineHeight"), 135).toInt(), 200);
    const QString lm = m_settings->value(QStringLiteral("reader/layoutMode"), QStringLiteral("paged")).toString();
    m_mode = (lm == QLatin1String("spread") || lm == QLatin1String("scroll")) ? lm : QStringLiteral("paged");
    const QString an = m_settings->value(QStringLiteral("reader/pageTurnAnimation"), QStringLiteral("none")).toString();
    m_anim = (an == QLatin1String("slide") || an == QLatin1String("fade")) ? an : QStringLiteral("none");
    m_startRight = m_settings->value(QStringLiteral("reader/startChaptersOnRight"), false).toBool();

    connect(this, &ReaderController::followingChanged, this, &ReaderController::updateGapState);
    m_tts = new TtsReader(this, m_settings, std::unique_ptr<TtsEngine>(o.ttsEngine));   // BEGIN/END tts: one line, the rest is in tts_reader.cpp

    connect(m_client, &BookBridgeClient::manifestReady, this, [this] {
        m_refetchAsked = false;   // a working login re-arms the one-shot refetch
        m_manifestAt = QDateTime::currentMSecsSinceEpoch();
        if (m_testing == QLatin1String("auto")) {   // offerCredentials worked: keep the password like a saved one
            const QString pw = m_autoPw;
            m_autoPw.clear();
            m_testing.clear();
            m_settings->setValue(QStringLiteral("bookbridge/user"), m_user);
            if (!m_account.isEmpty()) m_settings->setValue(QStringLiteral("bookbridge/account"), m_account);
            m_store->write(QString::fromLatin1(kAccountPrefix) + m_user, pw, [](const QString &) {});
            emit serverChanged();
            emit credentialsAccepted();
        } else if (!m_testing.isEmpty()) {
            { const int n = m_client->bookCount(); m_connection = n == 1 ? tr("Connected. 1 book has an ebook.") : tr("Connected. %1 books have an ebook.").arg(n); }
            m_testing.clear();
            emit connectionStatusChanged();
        }
        if (m_probing) {
            m_probing = false;
            if (m_client->hasBook(m_absId)) { setStatus(tr("Preparing the text alignment…"), true); m_client->fetchWordMap(m_absId); }
            else setStatus({}, false);
        }
    });
    connect(m_client, &BookBridgeClient::wordMapPending, this, [this](const QString &id, int) { if (id == m_absId) setStatus(tr("The server is aligning this book. Trying again shortly…"), true); });
    connect(m_client, &BookBridgeClient::wordMapReady, this, &ReaderController::onWordMap);
    connect(m_client, &BookBridgeClient::epubReady, this, &ReaderController::onEpub);
    connect(m_client, &BookBridgeClient::noEbook, this, [this](const QString &id) { if (id == m_absId) { setStatus({}, false); setAvailable(false); } });
    connect(m_client, &BookBridgeClient::failed, this, [this](const QString &op, const QString &id, const QString &err, bool auth) {
        if (m_testing == QLatin1String("auto") && op == QLatin1String("manifest")) {   // not the same login: undo quietly, the user is asked once
            m_autoPw.clear();
            m_testing.clear();
            m_client->configure(QUrl(), QString(), QString());
            m_conv->client()->configureLike(*m_client);
            emit serverChanged();
        } else if (!m_testing.isEmpty() && op == QLatin1String("manifest")) {
            m_connection = auth ? tr("The server rejected the user name or password.") : err;
            m_testing.clear();
            emit connectionStatusChanged();
        }
        // The server rotated the ebook sync key: ask the gateway for the current one, once (a second refusal is left to the person; no loop).
        if (auth && m_managed && m_testing.isEmpty() && !m_refetchAsked && !m_url.isEmpty()) { m_refetchAsked = true; emit managedLoginRejected(); }
        if (op == QLatin1String("manifest") && m_probing) { m_probing = false; setStatus(auth ? tr("Ebook sync: the server rejected the user name or password.") : tr("Ebook sync: %1").arg(err), false); }
        if ((op == QLatin1String("wordmap") || op == QLatin1String("epub")) && id == m_absId) { m_wantOpen = false; setStatus(tr("Ebook sync: %1").arg(err), false); }
    });
    m_relayout.setSingleShot(true);
    m_relayout.setInterval(80);
    connect(&m_relayout, &QTimer::timeout, this, &ReaderController::relayout);
    m_save.setSingleShot(true);
    m_save.setInterval(2500);
    connect(&m_save, &QTimer::timeout, this, &ReaderController::flushProgress);
    // The phone's UI process is frozen or killed soon after it leaves the foreground: a page turned in the last 2.5 s
    // used to be lost, and the book came back at an older place. Save now.
    if (qGuiApp)
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState st) {
            if (st != Qt::ApplicationActive) flushProgress();
        });
    initFeatures(o.annotationsPath);
    loadServerSettings();
}

ReaderController::~ReaderController() { m_tasks.waitIdle(); }   // pool builds post to `this`: let them finish first (pool_tasks.h)

// ------------------------------------------------------------------ server settings

void ReaderController::loadServerSettings()
{
    m_url = m_settings->value(QStringLiteral("bookbridge/url")).toString();
    m_user = m_settings->value(QStringLiteral("bookbridge/user")).toString();
    m_lanUrl = profileLanAddress(m_settings->value(QStringLiteral("bookbridge/lanUrl")).toString());   // an old, odd value is dropped
    m_managed = m_settings->value(QStringLiteral("bookbridge/managed")).toBool();
    if (m_url.isEmpty() || m_user.isEmpty()) return;
    const QString user = m_user;
    m_store->read(QString::fromLatin1(kAccountPrefix) + user, [this, user](const QString &pw, const QString &) {
        if (user == m_user && !pw.isEmpty()) applyConfig(pw);
    });
}

void ReaderController::setAccount(const QString &accountTag)
{
    if (accountTag.isEmpty() || accountTag == m_account) return;
    m_account = accountTag;
    if (m_url.isEmpty() && m_user.isEmpty()) return;
    const QString owner = m_settings->value(QStringLiteral("bookbridge/account")).toString();
    if (owner.isEmpty()) {
        m_settings->setValue(QStringLiteral("bookbridge/account"), m_account);   // saved before accounts were recorded: the first one signing in owns it
    } else if (owner != m_account) {
        qInfo("reader: the BookBridge login belongs to another account: cleared");
        clearServer();
    }
}

void ReaderController::applyConfig(const QString &password)
{
    m_client->configure(QUrl(effectiveUrl()), m_user, password);
    m_conv->client()->configureLike(*m_client);
    m_manifestAt = 0;
    emit serverChanged();
    if (!m_absId.isEmpty() && !m_available && !m_probing) startProbe();
}

void ReaderController::saveServer(const QString &url, const QString &user, const QString &password)
{
    const QString u = url.trimmed(), name = user.trimmed();
    if (u.isEmpty() || name.isEmpty()) { clearServer(); return; }
    m_url = u;
    m_user = name;
    m_lanUrl.clear();   // a typed address stands alone
    m_managed = false;  // a manual save is the person's own setting, whatever the server said before
    m_settings->remove(QStringLiteral("bookbridge/managed"));
    m_settings->remove(QStringLiteral("bookbridge/lanUrl"));
    m_settings->setValue(QStringLiteral("bookbridge/url"), m_url);
    m_settings->setValue(QStringLiteral("bookbridge/user"), m_user);
    if (!m_account.isEmpty()) m_settings->setValue(QStringLiteral("bookbridge/account"), m_account);
    m_connection.clear();
    emit connectionStatusChanged();
    const QString account = QString::fromLatin1(kAccountPrefix) + name;
    if (!password.isEmpty()) {
        m_store->write(account, password, [](const QString &) {});
        applyConfig(password);
    } else {   // keep the stored password
        m_store->read(account, [this, name](const QString &pw, const QString &) { if (name == m_user && !pw.isEmpty()) applyConfig(pw); });
    }
}

namespace {
bool plainUrl(const QUrl &u)
{
    return u.isValid() && (u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https")) && !u.host().isEmpty()
           && u.userInfo().isEmpty() && !u.hasFragment();
}

// A host that only exists on a home network: localhost, *.lan, *.local, or a private / loopback / link-local IP address.
bool privateHost(const QString &hostIn)
{
    QString h = hostIn.toLower();
    if (h.endsWith(QLatin1Char('.'))) h.chop(1);
    if (h == QLatin1String("localhost") || h.endsWith(QLatin1String(".lan")) || h.endsWith(QLatin1String(".local"))) return true;
    QHostAddress ip;
    if (!ip.setAddress(h)) return false;
    if (ip.isLoopback()) return true;
    if (ip.protocol() == QAbstractSocket::IPv4Protocol)
        return ip.isInSubnet(QHostAddress(QStringLiteral("10.0.0.0")), 8) || ip.isInSubnet(QHostAddress(QStringLiteral("172.16.0.0")), 12)
               || ip.isInSubnet(QHostAddress(QStringLiteral("192.168.0.0")), 16) || ip.isInSubnet(QHostAddress(QStringLiteral("169.254.0.0")), 16);
    return ip.isInSubnet(QHostAddress(QStringLiteral("fc00::")), 7) || ip.isInSubnet(QHostAddress(QStringLiteral("fe80::")), 10);
}
}

// The ebook sync address a profile may carry: https with a host, no credentials, no fragment (the ABS password hash goes there). Empty otherwise.
QString ReaderController::profileAddress(const QString &raw) const
{
    const QUrl u(raw.trimmed());
    if (!plainUrl(u)) return {};
    if (u.scheme() != QLatin1String("https") && !m_allowPlainProfile) return {};
    return u.toString(QUrl::StripTrailingSlash);
}

// The home-network address: http(s), but only to a private-range host (.lan, .local, localhost, RFC 1918). Anything else is ignored.
QString ReaderController::profileLanAddress(const QString &raw) const
{
    const QUrl u(raw.trimmed());
    if (!plainUrl(u)) return {};
    if (!privateHost(u.host()) && !m_allowPlainProfile) return {};
    return u.toString(QUrl::StripTrailingSlash);
}

void ReaderController::applyProfile(const QString &url, const QString &user, const QString &lanUrl)
{
    if (!m_url.isEmpty() || !m_client || m_client->isConfigured()) return;   // a saved server wins
    const QString addr = profileAddress(url);
    if (addr.isEmpty()) return;
    m_url = addr;
    m_lanUrl = profileLanAddress(lanUrl);
    m_user = user.trimmed();
    m_settings->setValue(QStringLiteral("bookbridge/url"), m_url);
    if (m_lanUrl.isEmpty()) m_settings->remove(QStringLiteral("bookbridge/lanUrl")); else m_settings->setValue(QStringLiteral("bookbridge/lanUrl"), m_lanUrl);
    if (!m_user.isEmpty()) m_settings->setValue(QStringLiteral("bookbridge/user"), m_user);
    emit serverChanged();
    emit profileApplied();
}

void ReaderController::gatewayProfile(const QString &url, const QString &user, const QString &lanUrl, bool personal)
{
    applyProfile(url, user, lanUrl);
    // Only when nothing works yet (no address+login pair): a typed login, and a managed one, both count as configured and stay.
    if (personal && m_adoptAsks < 2 && !m_url.isEmpty() && needsPassword() && m_testing.isEmpty()) { ++m_adoptAsks; emit adoptLoginWanted(); }
}

void ReaderController::setViaGateway(bool viaGateway)
{
    if (viaGateway == m_viaGateway) return;
    m_viaGateway = viaGateway;
    if (m_lanUrl.isEmpty() || !m_client->isConfigured()) return;
    m_client->rebase(QUrl(effectiveUrl()));
    m_conv->client()->configureLike(*m_client);
    m_manifestAt = 0;
    emit serverChanged();
}

bool ReaderController::setCredentials(const QString &userIn, const QString &key)
{
    const QString user = userIn.trimmed();
    if (m_url.isEmpty() || user.isEmpty() || key.isEmpty() || !m_client) return false;
    if (!m_user.isEmpty() && m_user != user) m_store->remove(QString::fromLatin1(kAccountPrefix) + m_user, [](const QString &) {});
    m_user = user;
    m_managed = true;
    m_settings->setValue(QStringLiteral("bookbridge/user"), m_user);
    m_settings->setValue(QStringLiteral("bookbridge/managed"), true);
    m_connection.clear();
    emit connectionStatusChanged();
    m_store->write(QString::fromLatin1(kAccountPrefix) + user, key, [](const QString &) {});
    applyConfig(key);
    return true;
}

void ReaderController::applyInvite(const QString &url, const QString &user, const QString &lanUrl, const QString &key)
{
    const QString addr = profileAddress(url), name = user.trimmed();
    if (addr.isEmpty() || name.isEmpty() || key.isEmpty()) return;
    // a different person's (or a different server's) saved login does not carry over to the new account
    if (!m_url.isEmpty() && (m_user != name || QUrl(m_url).toString(QUrl::StripTrailingSlash) != addr)) clearServer();
    applyProfile(addr, name, lanUrl);
    setCredentials(name, key);
}

void ReaderController::offerCredentials(const QString &absUser, const QString &password)
{
    if (!needsPassword() || password.isEmpty() || !m_testing.isEmpty()) return;
    const QString name = m_user.isEmpty() ? absUser.trimmed() : m_user;
    if (name.isEmpty()) return;
    m_user = name;
    m_autoPw = password;
    m_testing = QStringLiteral("auto");
    m_client->configure(QUrl(effectiveUrl()), name, password);
    m_conv->client()->configureLike(*m_client);
    m_manifestAt = 0;
    m_client->fetchManifest();
}

void ReaderController::clearServer()
{
    if (!m_user.isEmpty()) m_store->remove(QString::fromLatin1(kAccountPrefix) + m_user, [](const QString &) {});
    m_settings->remove(QStringLiteral("bookbridge/url"));
    m_settings->remove(QStringLiteral("bookbridge/lanUrl"));
    m_settings->remove(QStringLiteral("bookbridge/user"));
    m_settings->remove(QStringLiteral("bookbridge/account"));
    m_settings->remove(QStringLiteral("bookbridge/managed"));
    m_managed = false;
    m_url.clear();
    m_lanUrl.clear();
    m_user.clear();
    m_connection.clear();
    m_client->configure(QUrl(), QString(), QString());
    m_conv->client()->configureLike(*m_client);
    reset();
    emit serverChanged();
    emit connectionStatusChanged();
}

void ReaderController::testConnection()
{
    if (!configured()) { m_connection = tr("Enter the server address, user name and password first."); emit connectionStatusChanged(); return; }
    m_testing = QStringLiteral("1");
    m_connection = tr("Connecting…");
    emit connectionStatusChanged();
    m_client->fetchManifest();
}

// ------------------------------------------------------------------ book availability

void ReaderController::setStatus(const QString &text, bool busy)
{
    if (text == m_status && busy == m_busy) return;
    m_status = text;
    m_busy = busy;
    emit statusChanged();
}

void ReaderController::setAvailable(bool a)
{
    if (a == m_available) return;
    m_available = a;
    emit availableChanged();
}

void ReaderController::reset()
{
    if (m_ebookOnly) flushProgress();
    m_save.stop();
    if (m_ebookOnly) { m_ebookOnly = false; emit ebookOnlyChanged(); }
    m_ebookId.clear();
    m_formatRefused = false;
    m_startCfi.clear();
    m_lastSavedCfi.clear();
    m_pagedToEnd = m_endReported = m_pagingNow = false;
    m_holdSave = false;
    m_adopted = false;
    m_navCount = 0;
    m_pendingAdoptCfi.clear();
    m_pendingAdoptChapter.clear();
    m_ownCfi.clear();
    m_openedCfi.clear();
    if (m_open) { m_open = false; emit openChanged(); }
    m_wantOpen = false;
    m_probing = false;
    m_absId.clear();
    ++m_parseGen;                       // a book still being parsed is dropped when it arrives
    m_parsing = false;
    ++m_buildEpoch;                     // chapters still being built are dropped when they arrive
    m_audioPrefetch.clear();
    m_plainPending.clear();
    cancelNav();
    m_book.reset();
    m_wordMap.reset();
    m_align.reset();
    m_cur.reset();
    m_lru.clear();
    m_laid.clear();
    m_curKey.clear();
    m_curSpine = -1;
    m_page = 0;
    m_sentences = SentenceIndex();
    m_sentenceRange = {};
    m_spokenRange = {};
    m_audioPos = {};
    m_gapNow = false;
    m_guardAfterGap = false;
    m_pendingBack = {};
    updateGapState();
    m_toc.clear();
    resetFeatures();
    m_following = true;
    if (!m_warning.isEmpty()) { m_warning.clear(); emit warningChanged(); }
    setAvailable(false);
    setStatus({}, false);
    emit chapterChanged();
    emit pageChanged();
    emit followingChanged();
    bump();
}

void ReaderController::probe(const QString &absId)
{
    if (absId == m_absId && !absId.isEmpty()) return;
    m_playerBook = absId;
    if (m_ebookOnly) return;     // a player book change (emptying out, a media button, Android Auto, a continue action) must not close the ebook being read; closeReader() restores Read Along from m_playerBook
    reset();
    m_absId = absId;
    if (absId.isEmpty() || !configured()) return;
    startProbe();
}

void ReaderController::startProbe()
{
    if (m_absId.isEmpty() || !configured()) return;
    m_probing = true;
    setStatus(tr("Checking for an ebook…"), true);
    if (QDateTime::currentMSecsSinceEpoch() - m_manifestAt < kManifestTtlMs && m_manifestAt > 0) {
        m_probing = false;
        if (m_client->hasBook(m_absId)) { setStatus(tr("Preparing the text alignment…"), true); m_client->fetchWordMap(m_absId); }
        else setStatus({}, false);
        return;
    }
    m_client->fetchManifest();
}

void ReaderController::onWordMap(const QString &absId, const QByteArray &json)
{
    if (absId != m_absId) return;
    QString err;
    auto map = std::make_shared<WordMap>(WordMap::parse(json, &err));
    if (!map->isValid()) { setStatus(tr("Ebook sync: %1").arg(err), false); return; }
    m_wordMap = map;
    setStatus({}, false);
    setAvailable(true);
    if (m_wantOpen) openReader();
}

void ReaderController::setAudioChapters(const QVector<AudioChapter> &chapters)
{
    m_audioChapters = chapters;
    m_fallback = ChapterFallback(m_audioChapters, m_book.get());
}

// ------------------------------------------------------------------ opening

void ReaderController::openReader()
{
    if (m_ebookOnly) {                       // downloading already, or the book is here
        m_wantOpen = true;
        if (m_book) finishOpen();
        return;
    }
    if (!m_available || m_absId.isEmpty()) return;
    m_wantOpen = true;
    if (m_book) { finishOpen(); return; }
    if (m_parsing) return;                   // the downloaded book is being read: it opens when that is done
    setStatus(tr("Downloading the book…"), true);
    m_client->fetchEpub(m_absId);
}

void ReaderController::parseEpub(const QByteArray &epub, bool hash, std::function<void(ParsedEpub &)> done)
{
    const quint64 gen = ++m_parseGen;     // a newer request, or reset(), makes this result stale
    auto work = [epub, hash]() {
        auto r = std::make_shared<ParsedEpub>();
        r->book = EpubBook::open(epub, &r->error);
        if (r->book && hash) r->sha = QString::fromLatin1(QCryptographicHash::hash(epub, QCryptographicHash::Sha256).toHex());
        return r;
    };
    if (!m_asyncOpen) {
        m_parsing = false;
        auto r = work();
        done(*r);
        return;
    }
    m_parsing = true;
    m_tasks.begin();
    QThreadPool::globalInstance()->start([this, work, gen, done = std::move(done)]() mutable {
        PoolTasks::Scope scope(m_tasks);
        auto r = work();
        // Back on the GUI thread; `this` is only touched there, and only if it is still alive (QPointer through the queued call).
        QMetaObject::invokeMethod(this, [this, gen, r, done = std::move(done)]() mutable {
            if (gen != m_parseGen) return;       // reset() or a newer open ran meanwhile: drop this book
            m_parsing = false;
            done(*r);
        }, Qt::QueuedConnection);
    });
}

void ReaderController::onEpub(const QString &absId, const QByteArray &epub)
{
    if (absId != m_absId || !m_wordMap) return;
    parseEpub(epub, true, [this, absId](ParsedEpub &p) {
        if (absId != m_absId || !m_wordMap) return;
        if (!p.book) { m_wantOpen = false; setStatus(tr("Cannot open the book: %1").arg(p.error), false); return; }
        m_book = std::move(p.book);
        // The map was built from one particular EPUB: say so when the downloaded file is another one.
        const QString want = m_wordMap->epubSha256();
        m_warning = (!want.isEmpty() && want != p.sha) ? tr("This ebook file differs from the one the audio alignment was made for; the text may drift from the audio.") : QString();
        emit warningChanged();
        m_align = std::make_unique<Alignment>(m_wordMap, m_book.get(), [this](int spine) -> const ChapterDocument * {
            if (m_asyncBuild && !docAvailable(spine)) { prefetchForAudio(spine); return nullptr; }   // built in the background; the audio is applied again then
            return docFor(spine);
        });
        m_fallback = ChapterFallback(m_audioChapters, m_book.get());
        buildToc();
        setStatus({}, false);
        if (m_wantOpen) finishOpen();
    });
}

void ReaderController::finishOpen()
{
    int spine = -1, anchor = 0;
    if (m_ebookOnly) {
        const cfi::Parsed c = cfi::parse(m_startCfi);
        if (c.valid() && c.spineIndex < m_book->spine().size()) {
            spine = c.spineIndex;
            if (!c.path.isEmpty()) {
                if (awaitDoc(spine, false, [this] { finishOpen(); })) return;
                if (const ChapterDocument *d = docFor(spine)) anchor = qMax(0, d->docOffsetNear(c.path));
            }
        }
        // A place still in the front matter before the book's start mark and not read from (the first document at its top, or under
        // 0.5% of the book) is "not started": an earlier open that never paged left it. Open at the start mark instead.
        if (spine >= 0 && notStarted(spine, anchor)) spine = -1, anchor = 0;
        if (spine < 0 && m_curSpine < 0 && m_book->startSpine() >= 0) spine = m_book->startSpine();   // no place yet: where the book says reading starts, not its cover
        if (spine < 0) spine = m_curSpine >= 0 ? m_curSpine : adjacentSpine(-1, 1);
        if (spine < 0) { m_wantOpen = false; setStatus(tr("This book has no readable chapters."), false); return; }
        m_following = false;
        m_open = true;
        showChapter(spine, m_curSpine == spine && anchor == 0 ? viewStart() : anchor);
        if (m_loadSpine >= 0) m_openedAfterLoad = true;            // the chapter is being built: the opening place is known when it shows
        else m_openedCfi = currentLocation();
        emit followingChanged();
        emit openChanged();
        return;
    }
    if (m_audioSec >= 0) {
        m_audioPos = m_align->locate(m_audioSec);
        if (m_audioPos.valid()) { spine = m_audioPos.spineIndex; anchor = m_audioPos.offset; }
        else if (int fb = m_fallback.spineForSeconds(m_audioSec); fb >= 0) spine = fb;
    }
    if (spine < 0) spine = m_curSpine >= 0 ? m_curSpine : adjacentSpine(-1, 1);
    if (spine < 0) { setStatus(tr("This book has no readable chapters."), false); return; }
    m_following = true;
    m_open = true;
    m_gapNow = m_audioSec >= 0 && m_align->inGap(m_audioSec);
    m_guardAfterGap = false;
    m_pendingBack = {};
    showChapter(spine, spine == m_curSpine && m_audioPos.spineIndex != spine ? 0 : anchor);
    emit followingChanged();
    emit openChanged();
}

// True for a saved place that is only the unread front matter of a book that has a start-reading mark.
bool ReaderController::notStarted(int spine, int offset) const
{
    if (!m_book || m_book->startSpine() < 0 || spine < 0 || spine >= m_book->startSpine()) return false;
    if (spine == adjacentSpine(-1, 1) && offset <= 0) return true;
    double total = 0, before = 0;
    for (int i = 0; i < m_book->spine().size(); ++i) {
        if (!m_book->spine()[i].linear) continue;
        const double w = double(m_book->spineBytes(i));
        total += w;
        if (i < spine) before += w;
    }
    if (total <= 0) return false;
    double inside = 0;
    if (offset > 0)
        if (const ChapterDocument *d = const_cast<ReaderController *>(this)->docFor(spine); d && d->plainText().size() > 0)
            inside = double(offset) / d->plainText().size() * double(m_book->spineBytes(spine));
    return (before + inside) / total < 0.005;
}

bool ReaderController::frontMatter() const
{
    return m_book && m_curSpine >= 0 && m_book->startSpine() > m_curSpine;
}

bool ReaderController::canGoToStart() const
{
    return m_open && m_book && m_book->startSpine() >= 0 && m_curSpine != m_book->startSpine();
}

void ReaderController::goToStart()
{
    if (!m_open || !m_book || m_book->startSpine() < 0) return;
    showChapter(m_book->startSpine(), 0);
    userMoved();
}

void ReaderController::closeReader()
{
    if (!m_open && !m_wantOpen) return;
    if (m_ebookOnly) flushProgress();
    cancelNav();                        // a chapter still being built for this reader is not shown when it arrives
    m_open = false;
    m_wantOpen = false;
    updateGapState();
    if (!m_ebookOnly) m_client->syncNow(m_absId);
    emit openChanged();
    // Plain reading of the book that is playing: Read Along (word map) was dropped to open it, so restore it.
    if (m_ebookOnly && !m_playerBook.isEmpty() && m_playerBook == m_ebookId) {
        const QString id = m_playerBook;
        reset();
        probe(id);
    }
}

// ------------------------------------------------------------------ ebook items

void ReaderController::retry()
{
    if (m_ebookOnly && !m_ebookId.isEmpty()) {
        const QString id = m_ebookId, fmt = m_ebookFormat;
        reset();
        openEbookItem(id, fmt);
        return;
    }
    if (m_absId.isEmpty()) return;
    const QString id = m_absId;
    reset();
    probe(id);
    m_wantOpen = true;     // (probe() resets first) the book opens as soon as it is available
}

void ReaderController::openEbookItem(const QString &id, const QString &format)
{
    if (id.isEmpty()) {            // nothing to fetch: say so rather than show an empty page
        reset();
        setStatus(tr("This title has no ebook to open."), false);
        return;
    }
    if (m_ebookOnly && m_ebookId == id && m_book) {
        m_wantOpen = true;
        m_navCount = 0;                                  // a new visit: the conversion of the audio position may still move it
        if (!m_holdSave) m_ownCfi = currentLocation();   // (while an adopted place is on show the own place is the one saved before)
        finishOpen();
        return;
    }
    reset();
    m_ebookOnly = true;
    m_ebookId = id;
    m_ebookFormat = format;
    m_formatRefused = false;
    emit ebookOnlyChanged();
    if (!format.isEmpty() && format.compare(QLatin1String("epub"), Qt::CaseInsensitive) != 0) {
        m_formatRefused = true;
        setStatus(tr("Oriel reads EPUB books only; this one is a %1.").arg(format.toUpper()), false);
        emit statusChanged();
        return;
    }
    m_wantOpen = true;
    setStatus(tr("Downloading the book…"), true);
    emit ebookRequested(id);
}

void ReaderController::onEbookData(const QString &id, const QByteArray &epub, const QString &startCfi)
{
    if (!m_ebookOnly || id != m_ebookId) return;
    parseEpub(epub, false, [this, id, startCfi](ParsedEpub &p) { commitEbook(id, p, startCfi); });
}

void ReaderController::commitEbook(const QString &id, ParsedEpub &p, const QString &startCfi)
{
    if (!m_ebookOnly || id != m_ebookId) return;
    if (!p.book) { m_wantOpen = false; setStatus(tr("Cannot open the book: %1").arg(p.error), false); return; }
    m_book = std::move(p.book);
    m_startCfi = startCfi;
    m_ownCfi = startCfi;
    buildToc();
    setStatus({}, false);
    if (!m_pendingAdoptCfi.isEmpty()) {          // the conversion of the audio position was faster than the download
        const QString c = m_pendingAdoptCfi, ch = m_pendingAdoptChapter;
        m_pendingAdoptCfi.clear();
        m_pendingAdoptChapter.clear();
        int as = -1, os = -1;
        const int ao = cfiOffset(c, &as), oo = cfiOffset(startCfi, &os);
        if (as >= 0 && (os < 0 || os != as || qAbs(ao - oo) >= 600)) {   // not the same page or so: the audio's place wins
            m_startCfi = c;
            m_holdSave = true;
            m_adopted = true;
            emit locationAdopted(ch);
        }
    }
    if (m_wantOpen) finishOpen();
    else emit chapterChanged();
}

// ------------------------------------------------------------------ continue between listening and reading

void ReaderController::convertPosition(const QString &token, const QString &absId, bool toAudio, const QString &cfi, double sec)
{
    if (toAudio) m_conv->toAudio(token, absId, cfi);
    else m_conv->toText(token, absId, sec);
}

int ReaderController::cfiOffset(const QString &cfiStr, int *spine)
{
    *spine = -1;
    if (!m_book) return 0;
    const cfi::Parsed c = cfi::parse(cfiStr);
    if (!c.valid() || c.spineIndex >= m_book->spine().size()) return 0;
    *spine = c.spineIndex;
    if (c.path.isEmpty()) return 0;
    const ChapterDocument *d = docFor(c.spineIndex);
    return d ? qMax(0, d->docOffsetNear(c.path)) : 0;
}

bool ReaderController::showCfi(const QString &cfiStr)
{
    if (m_book) {
        const cfi::Parsed c = cfi::parse(cfiStr);
        if (c.valid() && c.spineIndex < m_book->spine().size() && !c.path.isEmpty() && awaitDoc(c.spineIndex, false, [this, cfiStr] { showCfi(cfiStr); })) return true;
    }
    int spine = -1;
    const int off = cfiOffset(cfiStr, &spine);
    if (spine < 0) return false;
    return showChapter(spine, off);
}

bool ReaderController::adoptLocation(const QString &id, const QString &cfiStr, const QString &chapter)
{
    if (!m_ebookOnly || id != m_ebookId || m_navCount > 0 || cfiStr.isEmpty()) return false;   // never move a reader the user has used
    if (!m_book) {                                // still downloading: applied when the book arrives
        m_pendingAdoptCfi = cfiStr;
        m_pendingAdoptChapter = chapter;
        return true;
    }
    if (!m_open) { m_pendingAdoptCfi = cfiStr; m_pendingAdoptChapter = chapter; return true; }
    {
        const cfi::Parsed c = cfi::parse(cfiStr);
        if (c.valid() && c.spineIndex < m_book->spine().size() && !c.path.isEmpty()
            && awaitDoc(c.spineIndex, false, [this, id, cfiStr, chapter] { adoptLocation(id, cfiStr, chapter); })) return true;
    }
    int as = -1, os = -1;
    const int ao = cfiOffset(cfiStr, &as);
    const int oo = cfiOffset(currentLocation(), &os);
    if (as < 0 || (os == as && qAbs(ao - oo) < 600)) return false;
    if (!showCfi(cfiStr)) return false;
    m_holdSave = true;
    m_adopted = true;
    emit locationAdopted(chapter);
    return true;
}

void ReaderController::restoreOwnLocation()
{
    if (!m_ebookOnly || !m_book) return;
    if (!m_ownCfi.isEmpty() ? showCfi(m_ownCfi) : showChapter(adjacentSpine(-1, 1), 0)) {
        m_holdSave = true;            // the reader's own place: the server has it already, nothing to save until the user moves
        m_adopted = false;
    }
}

QString ReaderController::currentLocation() const
{
    if (!m_cur || m_curSpine < 0) return {};
    int off = viewStart();
    const QString &t = m_cur->plainText();
    while (off < t.size() && t[off].isSpace()) ++off;
    return cfi::make(m_curSpine, m_cur->pathAt(off));
}

bool ReaderController::followRemoteCfi(const QString &id, const QString &cfi)
{
    if (!m_ebookOnly || !m_open || !m_book || id != m_ebookId || cfi.isEmpty() || cfi == m_lastSavedCfi) return false;
    const cfi::Parsed c = cfi::parse(cfi);
    if (!c.valid() || c.spineIndex >= m_book->spine().size()) return false;
    int anchor = 0;
    if (!c.path.isEmpty()) {
        if (awaitDoc(c.spineIndex, false, [this, id, cfi] { followRemoteCfi(id, cfi); })) return true;
        if (const ChapterDocument *d = docFor(c.spineIndex)) anchor = qMax(0, d->docOffsetNear(c.path));
    }
    m_lastSavedCfi = cfi;   // it is the server's already: do not save it back
    showChapter(c.spineIndex, anchor);
    return true;
}

void ReaderController::onEbookFailed(const QString &id, const QString &error)
{
    if (!m_ebookOnly || id != m_ebookId) return;
    m_wantOpen = false;
    setStatus(tr("Cannot download the book: %1").arg(error), false);
}

double ReaderController::readProgress() const
{
    if (!m_book || m_curSpine < 0 || !m_cur) return 0;
    double total = 0, before = 0;
    for (int i = 0; i < m_book->spine().size(); ++i) {
        if (!m_book->spine()[i].linear) continue;
        const double w = double(m_book->spineBytes(i));
        total += w;
        if (i < m_curSpine) before += w;
    }
    if (total <= 0) return 0;
    const int len = m_cur->plainText().size();
    const double inside = len > 0 ? double(viewStart()) / len : 0;
    return qBound(0.0, (before + inside * double(m_book->spineBytes(m_curSpine))) / total, 1.0);
}

void ReaderController::scheduleSave()
{
    if (m_ebookOnly && m_open && !m_holdSave) m_save.start();
}

void ReaderController::flushProgress()
{
    m_save.stop();
    if (!m_ebookOnly || !m_cur || m_curSpine < 0 || m_ebookId.isEmpty()) return;
    if (m_holdSave) return;           // an adopted place nobody has read from yet is not a reading position
    const QString loc = currentLocation();
    const bool atEnd = adjacentSpine(m_curSpine, 1) < 0 && atChapterEnd();
    if (!atEnd) m_pagedToEnd = m_endReported = false;      // moved away from the end: a later arrival counts afresh
    // "Finished" only when the user paged to the end of the last chapter (never a jump from the contents, notes, search or the End key),
    // and only once per arrival. An explicit "Mark as not finished" stays the way back.
    const bool finished = atEnd && m_pagedToEnd && !m_endReported;
    if (loc == m_openedCfi && !finished) return;   // still where the book opened, never paged or scrolled: nothing to remember (and never an unread cover position)
    if (loc == m_lastSavedCfi && !finished) return;
    m_lastSavedCfi = loc;
    if (finished) m_endReported = true;
    emit progressChanged(m_ebookId, loc, finished ? 1.0 : readProgress(), finished);
}

// ------------------------------------------------------------------ layout and navigation

QFont ReaderController::baseFont() const
{
    QFont f = QGuiApplication::font();
    if (m_family == QLatin1String("serif")) {
        f.setFamilies({QStringLiteral("Charter"), QStringLiteral("Iowan Old Style"), QStringLiteral("Georgia"), QStringLiteral("Noto Serif"),
                       QStringLiteral("DejaVu Serif"), QStringLiteral("Times New Roman")});
        f.setStyleHint(QFont::Serif);
    }
    f.setBold(false);
    f.setItalic(false);
    f.setPixelSize(qRound(m_fontPt * 96.0 / 72.0));
    return f;
}

RenderOptions ReaderController::renderOptions() const
{
    RenderOptions o;
    o.font = baseFont();
    o.viewport = textSize();
    o.lineHeightPercent = m_lineHeight;
    o.rtl = rtl();
    return o;
}

const ChapterDocument *ReaderController::docFor(int spine)
{
    if (!m_book) return nullptr;
    if (spine == m_curSpine && m_cur) return m_cur.get();
    for (const auto &d : m_lru)
        if (d->spineIndex() == spine) return d.get();
    for (const Laid &l : m_laid)                     // a laid-out chapter serves positions as well as an unlaid one
        if (l.doc->spineIndex() == spine) return l.doc.get();
    std::shared_ptr<ChapterDocument> d = ChapterDocument::build(*m_book, spine, renderOptions());
    m_lru.prepend(d);
    while (m_lru.size() > 3) m_lru.removeLast();
    return d.get();
}

// ------------------------------------------------------------------ background builds (R3S-6)

void ReaderController::setAsyncBuild(bool on)
{
    m_asyncBuild = on;
    if (m_conv) m_conv->setAsyncBuild(on);
}

//
// The heavy part of a chapter (XML and CSS parse, entity fix-up, text, image decode) runs on a pool thread, which also creates
// the QTextDocument and moves it to the GUI thread before handing it over (the builder is done with the document when it
// moves, so no two threads ever touch it). Only the layout runs here. Builds asked for a page the user has left are dropped
// (generation counter); reset() drops all of them (epoch).

QString ReaderController::optionsKey(const RenderOptions &o) const
{
    return o.font.key() + QLatin1Char('|') + QString::number(o.viewport.width(), 'f', 1) + QLatin1Char('x') + QString::number(o.viewport.height(), 'f', 1)
        + QLatin1Char('|') + QString::number(o.lineHeightPercent) + QLatin1Char('|') + QString::number(int(o.rtl));
}

bool ReaderController::docAvailable(int spine) const
{
    if (spine == m_curSpine && m_cur) return true;
    for (const auto &d : m_lru)
        if (d->spineIndex() == spine) return true;
    for (const Laid &l : m_laid)
        if (l.doc->spineIndex() == spine) return true;
    return false;
}

bool ReaderController::showReady(int spine) const
{
    const QString key = layoutKey(spine);
    if (spine == m_curSpine && m_cur && m_curKey == key) return true;
    for (const auto &d : m_lru)
        if (d->spineIndex() == spine) return true;
    for (const Laid &l : m_laid)
        if (l.key == key) return true;
    return false;
}

void ReaderController::setLoading(int spine)
{
    if (spine == m_loadSpine) return;
    m_loadSpine = spine;
    emit chapterLoadingChanged();
}

void ReaderController::cancelNav()
{
    ++m_navGen;
    m_followAfterLoad = m_openedAfterLoad = false;
    setLoading(-1);
}

void ReaderController::buildAsync(int spine, bool strict, DocCb cb)
{
    const RenderOptions opts = renderOptions();
    const QString okey = optionsKey(opts);
    const quint64 epoch = m_buildEpoch;
    std::shared_ptr<EpubBook> book = m_book;
    QThread *gui = thread();
    m_tasks.begin();
    QThreadPool::globalInstance()->start([this, spine, strict, cb = std::move(cb), opts, okey, epoch, book, gui]() mutable {
        PoolTasks::Scope scope(m_tasks);
        std::shared_ptr<ChapterDocument> d = ChapterDocument::build(*book, spine, opts);
        d->moveToThread(gui);
        QMetaObject::invokeMethod(this, [this, strict, cb = std::move(cb), okey, epoch, d = std::move(d), book = std::move(book)]() mutable {
            if (epoch != m_buildEpoch) return;                  // reset() ran: the book is gone
            if (strict && okey != optionsKey(renderOptions())) { cb(nullptr); return; }   // the font or size changed meanwhile
            cb(std::move(d));
        }, Qt::QueuedConnection);
    });
}

void ReaderController::startNav(int spine, quint64 gen, std::function<void()> then)
{
    buildAsync(spine, true, [this, spine, gen, then = std::move(then)](std::shared_ptr<ChapterDocument> d) mutable {
        if (gen != m_navGen) {                                   // the user moved on: keep the chapter for later, do not act on it
            if (d) { m_lru.prepend(d); while (m_lru.size() > 3) m_lru.removeLast(); }
            return;
        }
        if (!d) { startNav(spine, gen, std::move(then)); return; }   // built for the old settings: again for the current ones
        m_lru.prepend(d);
        while (m_lru.size() > 3) m_lru.removeLast();
        setLoading(-1);
        m_forceSync = true;
        then();
        m_forceSync = false;
        if (m_openedAfterLoad) { m_openedAfterLoad = false; m_openedCfi = currentLocation(); }
        if (m_followAfterLoad) {                                  // the user's move ended here: does it land on the audio's page?
            m_followAfterLoad = false;
            const bool f = audioOnCurrentPage();
            if (f != m_following) { m_following = f; emit followingChanged(); }
        }
        emit chapterLoaded();
    });
}

bool ReaderController::awaitDoc(int spine, bool forShow, std::function<void()> then)
{
    if (!m_asyncBuild || m_forceSync || !m_book || spine < 0 || spine >= m_book->spine().size()) return false;
    if (forShow ? showReady(spine) : docAvailable(spine)) {
        if (m_loadSpine >= 0 && forShow) cancelNav();           // a newer move that needs no build replaces the one that is waiting
        return false;
    }
    const quint64 gen = ++m_navGen;
    setLoading(spine);
    startNav(spine, gen, std::move(then));
    return true;
}

// The audio follower needs a chapter that is not built yet: build it, then apply the audio again.
void ReaderController::prefetchForAudio(int spine)
{
    if (m_audioPrefetch.contains(spine)) return;
    m_audioPrefetch.insert(spine);
    buildAsync(spine, false, [this, spine](std::shared_ptr<ChapterDocument> d) {
        m_audioPrefetch.remove(spine);
        if (!d) return;
        m_lru.prepend(d);
        while (m_lru.size() > 3) m_lru.removeLast();
        if (m_open && m_audioSec >= 0) applyAudio(false);
    });
}

void ReaderController::requestPlain(int spine)
{
    if (m_plainPending.contains(spine)) return;
    m_plainPending.insert(spine);
    buildAsync(spine, false, [this, spine](std::shared_ptr<ChapterDocument> d) {
        m_plainPending.remove(spine);
        if (!d) return;
        m_plainCache.insert(spine, d->plainText());
        m_search->resume();
    });
}

bool ReaderController::showChapter(int spine, int anchor)
{
    if (!m_book || spine < 0 || spine >= m_book->spine().size()) return false;
    const bool pagingNow = m_pagingNow;
    if (awaitDoc(spine, true, [this, spine, anchor, pagingNow] {
            const bool was = m_pagingNow;
            m_pagingNow = pagingNow;           // the page turn that asked for this chapter is still the cause
            showChapter(spine, anchor);
            m_pagingNow = was;
            if (pagingNow) notePagedToEnd();
        })) return true;
    if (!m_pagingNow) m_pagedToEnd = false;
    const QString key = layoutKey(spine);
    stashCurrent();                                 // the chapter on show keeps its layout for a later return (a rotation back, a chapter back)
    std::shared_ptr<ChapterDocument> doc;
    Paginator pager;
    bool laid = false;
    for (int i = 0; i < m_laid.size(); ++i)
        if (m_laid[i].key == key) { doc = m_laid[i].doc; pager = m_laid[i].pager; m_laid.removeAt(i); laid = true; break; }
    if (!doc) {
        for (int i = 0; i < m_lru.size(); ++i)
            if (m_lru[i]->spineIndex() == spine) { doc = m_lru.takeAt(i); break; }
    }
    if (!doc) doc = ChapterDocument::build(*m_book, spine, renderOptions());
    m_cur = doc;
    m_curSpine = spine;
    m_curKey = key;
    if (laid) m_pager = pager;
    else {
        QElapsedTimer t;
        t.start();
        m_pager.layout(m_cur->document(), textSize());
        m_lastLayoutMs = int(t.elapsed());
    }
    m_sentences = SentenceIndex::build(m_cur->plainText());
    m_sentenceRange = {};
    m_selAnchor = m_selFocus = -1;
    rebuildAnnotationCache();
    emit selectionChanged();
    m_spokenRange = {};
    emit chapterChanged();
    if (m_scroll) {
        m_scrollY = anchor == kLastPage ? maxScroll() : yForOffset(qMax(0, anchor));
        updateScrollView();
    } else {
        m_page = anchor == kLastPage ? m_pager.pageCount() - 1 : m_pager.pageForOffset(qMax(0, anchor));
        m_page = pairBase(m_page);              // a spread always starts on the same parity of page: the pairing stays the same
    }
    emit pageChanged();
    emit scrollChanged();
    emit annotationsChanged();
    m_lastBookmarked = pageBookmarked();
    updateHighlight();
    bump();
    scheduleSave();
    return true;
}

int ReaderController::adjacentSpine(int from, int dir) const
{
    if (!m_book) return -1;
    for (int i = from + dir; i >= 0 && i < m_book->spine().size(); i += dir)
        if (m_book->spine()[i].linear) return i;
    return -1;
}

void ReaderController::setViewport(double w, double h, double dpr)
{
    const QSizeF s(qMax(40.0, w), qMax(40.0, h));
    const bool sizeChanged = qAbs(s.width() - m_viewport.width()) > 0.5 || qAbs(s.height() - m_viewport.height()) > 0.5;
    const bool dprChanged = qAbs(dpr - m_dpr) > 0.01 && dpr > 0;
    m_viewport = s;
    if (dprChanged) m_dpr = dpr;
    const bool modeChanged = applyMode();
    if ((sizeChanged || modeChanged) && m_cur) {
        // A drag of the window edge sends a size every few milliseconds: lay out once it pauses (longer for a chapter that is slow
        // to lay out, shorter when the size is one already laid out), but never wait more than a second, so the text does not stay stretched through a long drag.
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (!m_relayout.isActive()) m_burstStart = now;
        bool cached = false;
        for (const Laid &l : std::as_const(m_laid)) cached = cached || l.key == layoutKey(m_curSpine);
        m_relayout.setInterval(cached ? 40 : qBound(80, m_lastLayoutMs, 250));
        if (now - m_burstStart < 1000 || !m_relayout.isActive()) m_relayout.start();
    }
    else if (dprChanged) bump();
}

void ReaderController::relayout() { relayoutKeeping(viewStart()); }

// Everything that decides how a chapter is laid out: the same key means the same pages.
QString ReaderController::layoutKey(int spine) const
{
    return QStringLiteral("%1|%2|%3|%4|%5|%6|%7")
        .arg(spine).arg(m_family).arg(m_fontPt).arg(m_lineHeight).arg(m_colW, 0, 'f', 1).arg(m_viewport.height(), 0, 'f', 1).arg(rtl() ? 1 : 0);
}

void ReaderController::stashCurrent()
{
    if (!m_cur || m_curKey.isEmpty()) return;
    for (int i = 0; i < m_laid.size(); ++i)
        if (m_laid[i].key == m_curKey) m_laid.removeAt(i--);
    m_laid.prepend({m_curKey, m_cur, m_pager});
    while (m_laid.size() > kLaidCache) m_laid.removeLast();
}

void ReaderController::relayoutKeeping(int anchor)
{
    if (!m_cur) return;
    // keep the reader's place: the audio position while following, else the first character of the page
    if (m_following && m_audioPos.valid() && m_audioPos.spineIndex == m_curSpine) anchor = m_audioPos.offset;
    m_lru.clear();                                  // built for the old size (images are fitted to it)
    const int spine = m_curSpine;
    const bool follow = m_following;
    const TextRange spoken = m_spokenRange;
    auto go = [this, spine, anchor, follow, spoken] {
        stashCurrent();
        m_cur.reset();
        m_curSpine = -1;
        showChapter(spine, anchor);
        if (spoken.valid()) { m_spokenRange = spoken; updateHighlight(); }   // reading aloud goes on across a resize
        m_following = follow;
    };
    if (awaitDoc(spine, true, go)) return;          // the old layout stays on show until the new one is built
    go();
}

void ReaderController::setPage(int p, bool byUser)
{
    p = qBound(0, p, qMax(0, m_pager.pageCount() - 1));
    if (m_scroll) { setScrollY(m_pager.pageTop(p), byUser); return; }
    p = pairBase(p);
    if (p == m_page) return;
    if (!m_pagingNow) m_pagedToEnd = false;
    m_page = p;
    if (m_selAnchor >= 0) { m_selAnchor = m_selFocus = -1; emit selectionChanged(); }
    emit pageChanged();
    emit annotationsChanged();
    bump();
    scheduleSave();
    if (byUser) userMoved();
}

bool ReaderController::audioOnCurrentPage() const
{
    return m_audioPos.valid() && m_audioPos.spineIndex == m_curSpine && viewContains(m_audioPos.offset);
}

void ReaderController::userMoved()
{
    ++m_navCount;
    if (m_holdSave) { m_holdSave = false; m_adopted = false; scheduleSave(); }   // read from here: now it is the reading position
    emit userNavigated();
    if (m_loadSpine >= 0) {            // the chapter it goes to is still being built: audio must not pull the reader back meanwhile
        m_followAfterLoad = true;
        if (m_following) { m_following = false; emit followingChanged(); }
        return;
    }
    const bool was = m_following;
    m_following = audioOnCurrentPage();   // landing on the audio's page picks follow mode up again
    if (was != m_following) emit followingChanged();
}

void ReaderController::nextPage()
{
    if (!m_open) return;
    struct Paging {
        ReaderController *r;
        explicit Paging(ReaderController *c) : r(c) { r->m_pagingNow = true; }
        ~Paging() { r->m_pagingNow = false; r->notePagedToEnd(); }
    } paging(this);
    if (m_scroll) {
        if (!atChapterEnd()) { setScrollY(m_scrollY + qMax<qreal>(40, m_viewport.height() - lineStep()), true); return; }
    } else if (m_page + m_slots < m_pager.pageCount()) { setPage(m_page + m_slots, true); return; }
    const int s = adjacentSpine(m_curSpine, 1);
    if (s >= 0) { showChapter(s, 0); userMoved(); }
}

// After a page turn: arriving at the end of the last chapter this way (not by a jump) is what lets the book count as finished.
void ReaderController::notePagedToEnd()
{
    if (m_cur && adjacentSpine(m_curSpine, 1) < 0 && atChapterEnd()) m_pagedToEnd = true;
}

void ReaderController::prevPage()
{
    if (!m_open) return;
    if (m_scroll) {
        if (!atChapterStart()) { setScrollY(m_scrollY - qMax<qreal>(40, m_viewport.height() - lineStep()), true); return; }
    } else if (m_page > 0) { setPage(m_page - m_slots, true); return; }
    const int s = adjacentSpine(m_curSpine, -1);
    if (s >= 0) { showChapter(s, kLastPage); userMoved(); }
}

void ReaderController::buildToc()
{
    m_toc.clear();
    if (!m_book) return;
    for (const TocEntry &e : m_book->toc())
        if (e.spineIndex >= 0)
            m_toc << QVariantMap{{QStringLiteral("title"), e.title}, {QStringLiteral("level"), e.level}, {QStringLiteral("spine"), e.spineIndex}, {QStringLiteral("fragment"), e.fragment}};
    if (m_toc.isEmpty()) {
        int n = 0;
        for (int i = 0; i < m_book->spine().size(); ++i)
            if (m_book->spine()[i].linear)
                m_toc << QVariantMap{{QStringLiteral("title"), tr("Section %1").arg(++n)}, {QStringLiteral("level"), 0}, {QStringLiteral("spine"), i}, {QStringLiteral("fragment"), QString()}};
    }
}

void ReaderController::goToToc(int index)
{
    if (!m_open || index < 0 || index >= m_toc.size()) return;
    const QVariantMap e = m_toc[index].toMap();
    const int spine = e.value(QStringLiteral("spine")).toInt();
    const QString frag = e.value(QStringLiteral("fragment")).toString();
    int anchor = 0;
    if (!frag.isEmpty()) {
        if (awaitDoc(spine, false, [this, index] { goToToc(index); })) return;
        if (const ChapterDocument *d = docFor(spine)) anchor = qMax(0, d->anchorOffset(frag));
    }
    showChapter(spine, anchor);
    userMoved();
}

void ReaderController::jumpToAudio()
{
    if (!m_open) return;
    m_following = true;
    emit followingChanged();
    applyAudio(true);
}

bool ReaderController::canPlayFromHere() const
{
    return m_open && m_align && m_curSpine >= 0;
}

void ReaderController::playFromHere()
{
    if (!canPlayFromHere()) return;
    int off = viewStart();
    const QString &t = m_cur->plainText();
    while (off < t.size() && t[off].isSpace()) ++off;
    double sec = m_align->secondsFor(m_curSpine, off);
    if (sec < 0) sec = m_fallback.secondsForSpine(m_curSpine);
    if (sec < 0) { setStatus(tr("This part of the book is not covered by the audio alignment."), false); return; }
    m_following = true;
    emit followingChanged();
    emit seekRequested(sec);
}

// ------------------------------------------------------------------ audio follow and highlight

void ReaderController::onAudioPosition(double sec)
{
    m_audioSec = sec;
    if (!m_open || !m_align) return;
    applyAudio(false);
}

// Drift guard: how far behind the held position (characters, same chapter) a point after a gap may be and still count as
// in-flow. Further back, it is believed only when the next point agrees (one stray alignment point must not yank the page).
static constexpr int kBackToleranceChars = 200;

void ReaderController::updateGapState()
{
    const bool shown = m_gapNow && m_following && m_open && m_align;
    if (shown == m_inGapShown) return;
    m_inGapShown = shown;
    emit audioInGapChanged();
}

// True when np may replace the held position. Only called for the first points after a gap.
bool ReaderController::acceptAfterGap(const TextPosition &np)
{
    const TextPosition &held = m_audioPos;
    const bool behind = np.spineIndex < held.spineIndex
        || (np.spineIndex == held.spineIndex && np.offset < held.offset - kBackToleranceChars);
    if (!behind) { m_guardAfterGap = false; m_pendingBack = {}; return true; }   // forward (any distance) or close: take it
    const TextPosition &p = m_pendingBack;
    if (p.valid() && np.point != p.point && np.spineIndex == p.spineIndex && qAbs(np.offset - p.offset) <= kBackToleranceChars) {
        m_guardAfterGap = false;       // two different points agree: the text really is further back
        m_pendingBack = {};
        return true;
    }
    if (!p.valid() || np.point != p.point) m_pendingBack = np;   // a new candidate replaces a disagreeing one
    return false;
}

void ReaderController::applyAudio(bool force)
{
    if (!m_open || !m_align || m_audioSec < 0) return;
    const bool gap = m_align->inGap(m_audioSec);
    const bool gapEnded = m_gapNow && !gap;
    m_gapNow = gap;
    updateGapState();
    if (gap && m_audioPos.valid()) {      // hold: no page turn, no highlight advance, no extrapolation, never backwards
        if (force) {
            if (m_audioPos.spineIndex != m_curSpine) showChapter(m_audioPos.spineIndex, m_audioPos.offset);
            else showPosition(m_audioPos.offset, false);
        }
        updateHighlight();
        return;
    }
    if (gapEnded) m_guardAfterGap = true;
    const TextPosition np = m_align->locate(m_audioSec);
    if (force) { m_guardAfterGap = false; m_pendingBack = {}; }
    else if (m_guardAfterGap && np.valid() && m_audioPos.valid() && !acceptAfterGap(np)) {
        updateHighlight();                // outlier: keep the held position
        return;
    }
    m_audioPos = np;
    if (m_audioPos.valid()) {
        if (m_following || force) {
            if (m_audioPos.spineIndex != m_curSpine) showChapter(m_audioPos.spineIndex, m_audioPos.offset);
            else showPosition(m_audioPos.offset, false);
        }
    } else if (m_following || force) {   // not covered by the word map: chapter-level fallback by title
        const int fb = m_fallback.spineForSeconds(m_audioSec);
        if (fb >= 0 && fb != m_curSpine) showChapter(fb, 0);
    }
    updateHighlight();
}

void ReaderController::updateHighlight()
{
    TextRange r;
    if (m_highlight && m_spokenRange.valid()) r = m_spokenRange;
    else if (m_highlight && m_audioPos.kind == TextPosition::Exact && m_audioPos.spineIndex == m_curSpine && m_cur)
        r = m_sentences.rangeAt(m_audioPos.offset);
    if (r.start == m_sentenceRange.start && r.end == m_sentenceRange.end) return;
    m_sentenceRange = r;
    bump();
}

// ---- BEGIN text-to-speech support
void ReaderController::speakAt(TextRange r)
{
    if (!m_open || !m_cur) return;
    m_spokenRange = r;
    showPosition(r.start, false);   // the debounced position save follows the page
    updateHighlight();
}

void ReaderController::clearSpoken()
{
    if (!m_spokenRange.valid()) return;
    m_spokenRange = {};
    updateHighlight();
}

bool ReaderController::advanceChapterForSpeech()
{
    const int s = adjacentSpine(m_curSpine, 1);
    if (!m_open || s < 0) return false;
    return showChapter(s, 0);
}
// ---- END text-to-speech support

QString ReaderController::currentSentence() const
{
    return m_cur && m_sentenceRange.valid() ? m_cur->plainText().mid(m_sentenceRange.start, m_sentenceRange.end - m_sentenceRange.start) : QString();
}

// ------------------------------------------------------------------ display

void ReaderController::bump()
{
    ++m_revision;
    emit revisionChanged();
}

void ReaderController::setHighlight(bool on)
{
    if (on == m_highlight) return;
    m_highlight = on;
    m_settings->setValue(QStringLiteral("reader/highlight"), on);
    emit displayChanged();
    updateHighlight();
    bump();
}

void ReaderController::setFontSize(double pt)
{
    pt = qBound(8.0, pt, 40.0);
    if (qAbs(pt - m_fontPt) < 0.01) return;
    m_fontPt = pt;
    m_settings->setValue(QStringLiteral("reader/fontPt"), pt);
    emit displayChanged();
    if (m_cur) relayout();
}

void ReaderController::setLineHeight(int percent)
{
    percent = qBound(110, percent, 200);
    if (percent == m_lineHeight) return;
    m_lineHeight = percent;
    m_settings->setValue(QStringLiteral("reader/lineHeight"), percent);
    emit displayChanged();
    if (m_cur) relayout();
}

QString ReaderController::pageText() const
{
    if (!m_open || !m_cur) return {};
    const QString &t = m_cur->plainText();
    const int a = viewStart(), b = viewEnd();
    return b > a ? t.mid(a, b - a).trimmed() : QString();
}

void ReaderController::setFontFamily(const QString &f)
{
    const QString v = f == QLatin1String("sans") ? QStringLiteral("sans") : QStringLiteral("serif");
    if (v == m_family) return;
    m_family = v;
    m_settings->setValue(QStringLiteral("reader/family"), v);
    emit displayChanged();
    if (m_cur) relayout();
}

void ReaderController::setTheme(const QString &t)
{
    const QString v = (t == QLatin1String("light") || t == QLatin1String("dark") || t == QLatin1String("sepia")) ? t : QStringLiteral("auto");
    if (v == m_theme) return;
    m_theme = v;
    m_settings->setValue(QStringLiteral("reader/theme"), v);
    emit displayChanged();
    bump();
}

void ReaderController::setSystemDark(bool d)
{
    if (d == m_systemDark) return;
    m_systemDark = d;
    emit displayChanged();
    bump();
}

QColor ReaderController::pageColor() const { return colorsFor(m_theme, m_systemDark).page; }
QColor ReaderController::textColor() const { return colorsFor(m_theme, m_systemDark).text; }

QString ReaderController::bookTitle() const { return m_book ? m_book->title() : QString(); }

QString ReaderController::chapterTitle() const
{
    if (!m_book || m_curSpine < 0) return {};
    const QString t = m_book->chapterTitle(m_curSpine);
    return t.isEmpty() ? m_book->title() : t;
}

QImage ReaderController::renderPage()
{
    const Colors c = colorsFor(m_theme, m_systemDark);
    QImage img(QSize(qRound(m_viewport.width() * m_dpr), qRound(m_viewport.height() * m_dpr)), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(m_dpr);
    img.fill(c.page);
    if (!m_cur) return img;
    QPainter p(&img);
    p.setRenderHints(QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    // One region per column: a page (a spread has two) or the scrolled window of the chapter.
    const int regions = m_scroll ? 1 : m_slots;
    for (int slot = 0; slot < regions; ++slot) {
        qreal top, height;
        int pgStart, pgEnd;
        if (m_scroll) {
            top = m_scrollY;
            height = qMax<qreal>(1.0, qMin<qreal>(m_viewport.height(), docHeight() - m_scrollY));
            pgStart = 0;
            pgEnd = INT_MAX;
        } else {
            const int pg = m_page + slot;
            if (pg < 0) continue;                    // the blank left page before a chapter that starts on the right
            if (pg >= m_pager.pageCount()) {         // the chapter ended on a left page: a quiet mark on the empty one
                p.save();
                QColor mark = c.text;
                mark.setAlphaF(0.28);
                p.setPen(Qt::NoPen);
                p.setBrush(mark);
                const double cx = slotX(slot) + m_colW / 2, cy = m_viewport.height() / 2;
                for (int d = -1; d <= 1; ++d) p.drawEllipse(QPointF(cx + d * 14, cy), 2.0, 2.0);
                p.restore();
                break;
            }
            top = m_pager.pageTop(pg);
            height = qMax(1.0, m_pager.pageContentHeight(pg));
            pgStart = m_pager.pageStart(pg);
            pgEnd = m_pager.pageEnd(pg);
        }
        p.save();
        p.translate(slotX(slot), -top);
        const QRectF clip(0, top, m_colW, height);
        p.setClipRect(clip);
        QAbstractTextDocumentLayout::PaintContext ctx;
        ctx.clip = clip;
        ctx.palette.setColor(QPalette::Text, c.text);
        auto addSel = [&](int a, int b, const QColor &col) {
            if (b <= a || b <= pgStart || a >= pgEnd) return;
            QTextCursor cur(m_cur->document());
            cur.setPosition(a);
            cur.setPosition(b, QTextCursor::KeepAnchor);
            QAbstractTextDocumentLayout::Selection sel;
            sel.cursor = cur;
            sel.format.setBackground(col);
            ctx.selections.append(sel);
        };
        for (const HlRange &h : m_hlRanges) addSel(h.start, h.end, c.user);
        if (m_search->query().size() >= 2 || !m_search->hits().isEmpty()) {
            const auto &hits = m_search->hits();
            for (int i = 0; i < hits.size(); ++i) {
                if (hits[i].spine != m_curSpine) continue;
                addSel(hits[i].offset, hits[i].offset + hits[i].length, i == m_matchCur ? c.findCur : c.find);
            }
        }
        if (m_sentenceRange.valid() && m_highlight) addSel(m_sentenceRange.start, m_sentenceRange.end, c.mark);
        if (hasSelection()) { const TextRange r = selectionRange(); addSel(r.start, r.end, c.sel); }
        m_cur->document()->documentLayout()->draw(&p, ctx);
        p.restore();
    }
    return img;
}

// ------------------------------------------------------------------ layout modes: paged, spread, scroll

int ReaderController::pairBase(int p) const
{
    if (m_slots != 2) return p;
    const int lead = m_startRight ? 1 : 0;
    return p - ((p + lead) & 1);
}

double ReaderController::slotX(int slot) const
{
    if (m_slots != 2) return 0;
    const int visual = rtl() ? 1 - slot : slot;      // a right-to-left book: its first page is the right one
    return visual * (m_colW + kSpreadGap);
}

void ReaderController::setStartChaptersOnRight(bool on)
{
    if (on == m_startRight) return;
    m_startRight = on;
    m_settings->setValue(QStringLiteral("reader/startChaptersOnRight"), on);
    emit layoutChanged();
    if (m_cur && m_slots == 2 && !m_scroll) {
        m_page = pairBase(m_pager.pageForOffset(viewStart()));
        if (m_selAnchor >= 0) { m_selAnchor = m_selFocus = -1; emit selectionChanged(); }
        emit pageChanged();
        emit annotationsChanged();
        bump();
    }
}

bool ReaderController::applyMode()
{
    const bool scroll = m_modesEnabled && m_mode == QLatin1String("scroll");
    const bool spread = m_modesEnabled && m_mode == QLatin1String("spread") && m_viewport.width() >= kSpreadMinWidth;
    const int nslots = spread ? 2 : 1;
    const double colW = spread ? (m_viewport.width() - kSpreadGap) / 2 : m_viewport.width();
    const bool changed = scroll != m_scroll || nslots != m_slots || qAbs(colW - m_colW) > 0.5;
    m_scroll = scroll;
    m_slots = nslots;
    m_colW = colW;
    if (changed) emit layoutChanged();
    return changed;
}

void ReaderController::setLayoutMode(const QString &m)
{
    const QString v = (m == QLatin1String("spread") || m == QLatin1String("scroll")) ? m : QStringLiteral("paged");
    if (v == m_mode) return;
    m_mode = v;
    m_settings->setValue(QStringLiteral("reader/layoutMode"), v);
    emit layoutChanged();
    const int keep = m_cur ? viewStart() : 0;      // before the mode changes what "the view" means
    if (applyMode() && m_cur) relayoutKeeping(keep);
}

void ReaderController::setModesEnabled(bool on)
{
    if (on == m_modesEnabled) return;
    m_modesEnabled = on;
    emit layoutChanged();
    const int keep = m_cur ? viewStart() : 0;
    if (applyMode() && m_cur) relayoutKeeping(keep);
}

void ReaderController::setPageTurnAnimation(const QString &a)
{
    const QString v = (a == QLatin1String("slide") || a == QLatin1String("fade")) ? a : QStringLiteral("none");
    if (v == m_anim) return;
    m_anim = v;
    m_settings->setValue(QStringLiteral("reader/pageTurnAnimation"), v);
    emit layoutChanged();
}

qreal ReaderController::docHeight() const
{
    return m_cur ? m_cur->document()->documentLayout()->documentSize().height() : 0;
}

qreal ReaderController::maxScroll() const
{
    return qMax<qreal>(0, docHeight() - m_viewport.height());
}

double ReaderController::scrollPosition() const
{
    const qreal m = maxScroll();
    return m_scroll && m > 0 ? qBound<qreal>(0, m_scrollY / m, 1) : 0;
}

double ReaderController::scrollSize() const
{
    const qreal h = docHeight();
    return m_scroll && h > 0 ? qBound<qreal>(0.02, m_viewport.height() / h, 1) : 1;
}

qreal ReaderController::lineStep() const
{
    return m_fontPt * 96.0 / 72.0 * m_lineHeight / 100.0;
}

qreal ReaderController::yForOffset(int off) const
{
    if (!m_cur) return 0;
    const QTextBlock b = m_cur->document()->findBlock(off);
    if (!b.isValid() || !b.layout()) return 0;
    const QTextLine line = b.layout()->lineForTextPosition(qBound(0, off - b.position(), qMax(0, b.length() - 1)));
    return b.layout()->position().y() + (line.isValid() ? line.y() : 0);
}

void ReaderController::updateScrollView()
{
    if (!m_cur) return;
    m_scrollY = qBound<qreal>(0, m_scrollY, maxScroll());
    QAbstractTextDocumentLayout *lay = m_cur->document()->documentLayout();
    const int len = qMax(0, m_cur->document()->characterCount() - 1);
    const int s = m_scrollY <= 0.5 ? 0 : qBound(0, lay->hitTest(QPointF(0, m_scrollY + 1), Qt::FuzzyHit), len);
    const int e = m_scrollY >= maxScroll() - 0.5 ? len
        : qBound(s, lay->hitTest(QPointF(m_colW, m_scrollY + m_viewport.height() - 1), Qt::FuzzyHit) + 1, len);
    m_scrollStart = s;
    m_scrollEnd = e;
    m_page = m_pager.pageForOffset(s);
}

void ReaderController::setScrollY(qreal y, bool byUser)
{
    if (!m_scroll || !m_cur) return;
    y = qBound<qreal>(0, y, maxScroll());
    if (qAbs(y - m_scrollY) < 0.01) return;
    if (!m_pagingNow) m_pagedToEnd = false;
    const int oldPage = m_page;
    m_scrollY = y;
    updateScrollView();
    emit scrollChanged();
    if (m_page != oldPage) emit pageChanged();
    const bool bm = pageBookmarked();
    if (bm != m_lastBookmarked) { m_lastBookmarked = bm; emit annotationsChanged(); }
    bump();
    scheduleSave();
    if (byUser) userMoved();
}

bool ReaderController::scrollBy(double px)
{
    if (!m_scroll || !m_open || !m_cur) return false;
    const qreal before = m_scrollY;
    m_pagingNow = true;                     // a wheel or touch scroll is reading, not a jump
    setScrollY(m_scrollY + px, true);
    m_pagingNow = false;
    notePagedToEnd();
    return qAbs(m_scrollY - before) > 0.01;
}

void ReaderController::scrollLines(int n)
{
    scrollBy(n * lineStep());
}

void ReaderController::scrollToFraction(double f)
{
    if (!m_scroll || !m_open) return;
    setScrollY(qBound(0.0, f, 1.0) * maxScroll(), true);
}

bool ReaderController::atChapterEnd() const
{
    if (!m_cur) return true;
    return m_scroll ? m_scrollY >= maxScroll() - 0.5 : m_page + m_slots >= m_pager.pageCount();
}

bool ReaderController::atChapterStart() const
{
    return !m_cur || (m_scroll ? m_scrollY <= 0.5 : m_page <= 0);
}

int ReaderController::viewStart() const
{
    return m_scroll ? m_scrollStart : m_pager.pageStart(m_page);
}

int ReaderController::viewEnd() const
{
    return m_scroll ? m_scrollEnd : m_pager.pageEnd(qMin(m_page + m_slots - 1, qMax(0, m_pager.pageCount() - 1)));
}

bool ReaderController::viewContains(int off) const
{
    if (m_scroll) return m_cur && off >= m_scrollStart && (off < m_scrollEnd || m_scrollEnd >= m_cur->plainText().size() - 1);
    const int pg = m_pager.pageForOffset(off);
    return pg >= m_page && pg < m_page + m_slots;
}

// Follow-audio, speech, search and links: bring a position into view. Paged: its page. Scroll: left alone when its line is already
// in view (the text then keeps still while it is read), else the line goes a fifth of the way down the window.
void ReaderController::showPosition(int off, bool byUser)
{
    if (!m_scroll) { setPage(m_pager.pageForOffset(qMax(0, off)), byUser); return; }
    const qreal y = yForOffset(qMax(0, off));
    if (y >= m_scrollY && y + lineStep() <= m_scrollY + m_viewport.height()) return;
    setScrollY(y - m_viewport.height() * 0.2, byUser);
}

// ------------------------------------------------------------------ chapter and book moves

void ReaderController::nextChapter()
{
    const int s = adjacentSpine(m_curSpine, 1);
    if (!m_open || s < 0) return;
    showChapter(s, 0);
    userMoved();
}

void ReaderController::prevChapter()
{
    if (!m_open) return;
    if (!atChapterStart()) { chapterStart(); return; }      // like a media player's "previous": first back to the top of this chapter
    const int s = adjacentSpine(m_curSpine, -1);
    if (s < 0) return;
    showChapter(s, 0);
    userMoved();
}

void ReaderController::chapterStart()
{
    if (!m_open || !m_cur) return;
    if (m_scroll) setScrollY(0, true);
    else setPage(0, true);
}

void ReaderController::chapterEnd()
{
    if (!m_open || !m_cur) return;
    if (m_scroll) setScrollY(maxScroll(), true);
    else setPage(m_pager.pageCount() - 1, true);
}

void ReaderController::bookStart()
{
    if (!m_open) return;
    const int s = adjacentSpine(-1, 1);
    if (s < 0) return;
    if (s == m_curSpine) { chapterStart(); return; }
    showChapter(s, 0);
    userMoved();
}

void ReaderController::bookEnd()
{
    if (!m_open || !m_book) return;
    const int s = adjacentSpine(m_book->spine().size(), -1);
    if (s < 0) return;
    if (s == m_curSpine) { chapterEnd(); return; }
    showChapter(s, kLastPage);
    userMoved();
}

} // namespace abp
